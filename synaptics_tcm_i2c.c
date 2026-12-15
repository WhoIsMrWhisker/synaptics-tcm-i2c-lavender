// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/interrupt.h>
#include <linux/input.h>
#include <linux/input/mt.h>
#include <linux/delay.h>
#include <linux/of.h>

#define TCM_MESSAGE_MARKER              0xA5
#define REPORT_IDENTIFY                 0x10
#define REPORT_TOUCH                    0x11

#define CMD_IDENTIFY                    0x02
#define CMD_ENABLE_REPORT               0x05
#define CMD_EXIT_DEEP_SLEEP             0x0E
#define CMD_RUN_APP_FIRMWARE            0x14
#define CMD_SET_DYNAMIC_CONFIG          0x22

#define DC_NO_DOZE                      0x02
#define MODE_BOOTLOADER                 0x0B
#define MAX_FINGERS                     10
#define MAX_BUF_SIZE                    128

struct syna_tcm_data {
    struct i2c_client *client;
    struct input_dev *input;
    u32 max_x;
    u32 max_y;
    u8 buf[MAX_BUF_SIZE];
};

static int syna_tcm_i2c_read(struct syna_tcm_data *tcm, u8 *data, size_t len)
{
    int ret = i2c_master_recv(tcm->client, data, len);
    return (ret == len) ? 0 : (ret < 0 ? ret : -EIO);
}

static int syna_tcm_i2c_write(struct syna_tcm_data *tcm, const u8 *data, size_t len)
{
    int ret = i2c_master_send(tcm->client, data, len);
    return (ret == len) ? 0 : (ret < 0 ? ret : -EIO);
}

static int syna_tcm_send_cmd(struct syna_tcm_data *tcm, u8 cmd, const u8 *payload, u16 len)
{
    u8 out[32];
    if (len + 3 > sizeof(out))
        return -EINVAL;
    out[0] = cmd;
    out[1] = len & 0xFF;
    out[2] = (len >> 8) & 0xFF;
    if (len && payload)
        memcpy(&out[3], payload, len);
    return syna_tcm_i2c_write(tcm, out, len + 3);
}

/* TD4320 packet format: 1 header byte + N * 4-byte records [status|slot, x_lo, (y_lo<<4)|x_hi, y_hi] */
static void syna_tcm_parse_touch(struct syna_tcm_data *tcm, const u8 *data, u16 len)
{
    bool seen[MAX_FINGERS] = { false };
    int offset = 1;
    int i;

    while (offset + 4 <= len) {
        u8 hdr    = data[offset];
        u8 status = (hdr >> 4) & 0x0F;
        u8 slot   = hdr & 0x0F;
        u16 x     = data[offset + 1] | ((data[offset + 2] & 0x0F) << 8);
        u16 y     = ((data[offset + 2] >> 4) & 0x0F) | (data[offset + 3] << 4);
        offset += 4;

        if (slot >= MAX_FINGERS)
            continue;

        if (status != 0) {
            if (x >= tcm->max_x) x = tcm->max_x - 1;
            if (y >= tcm->max_y) y = tcm->max_y - 1;
            seen[slot] = true;
            input_mt_slot(tcm->input, slot);
            input_mt_report_slot_state(tcm->input, MT_TOOL_FINGER, true);
            input_report_abs(tcm->input, ABS_MT_POSITION_X, x);
            input_report_abs(tcm->input, ABS_MT_POSITION_Y, y);
        }
    }

    for (i = 0; i < MAX_FINGERS; i++) {
        if (!seen[i]) {
            input_mt_slot(tcm->input, i);
            input_mt_report_slot_state(tcm->input, MT_TOOL_FINGER, false);
        }
    }

    input_mt_sync_frame(tcm->input);
    input_sync(tcm->input);
}

static irqreturn_t syna_tcm_irq_handler(int irq, void *dev_id)
{
    struct syna_tcm_data *tcm = dev_id;
    u8 code;
    u16 len;

    if (syna_tcm_i2c_read(tcm, tcm->buf, MAX_BUF_SIZE) < 0)
        return IRQ_HANDLED;

    if (tcm->buf[0] != TCM_MESSAGE_MARKER)
        return IRQ_HANDLED;

    code = tcm->buf[1];
    len = tcm->buf[2] | (tcm->buf[3] << 8);

    if (code == REPORT_IDENTIFY && len >= 2) {
        u8 mode = tcm->buf[5];
        dev_info(&tcm->client->dev, "TCM Identify: mode=0x%02x\n", mode);
        if (mode == MODE_BOOTLOADER)
            syna_tcm_send_cmd(tcm, CMD_RUN_APP_FIRMWARE, NULL, 0);
    } else if (code == REPORT_TOUCH && len > 0) {
        syna_tcm_parse_touch(tcm, &tcm->buf[4], min_t(u16, len, MAX_BUF_SIZE - 4));
    }

    return IRQ_HANDLED;
}

static int syna_tcm_probe(struct i2c_client *client)
{
    struct device *dev = &client->dev;
    struct syna_tcm_data *tcm;
    u8 report_id = REPORT_TOUCH;
    u8 no_doze[3] = { DC_NO_DOZE, 0x01, 0x00 };
    int ret;

    tcm = devm_kzalloc(dev, sizeof(*tcm), GFP_KERNEL);
    if (!tcm)
        return -ENOMEM;

    tcm->client = client;
    i2c_set_clientdata(client, tcm);

    if (device_property_read_u32(dev, "touchscreen-size-x", &tcm->max_x))
        tcm->max_x = 1080;
    if (device_property_read_u32(dev, "touchscreen-size-y", &tcm->max_y))
        tcm->max_y = 2340;

    tcm->input = devm_input_allocate_device(dev);
    if (!tcm->input)
        return -ENOMEM;

    tcm->input->name = "Synaptics TCM Touchscreen";
    tcm->input->id.bustype = BUS_I2C;

    input_set_abs_params(tcm->input, ABS_MT_POSITION_X, 0, tcm->max_x - 1, 0, 0);
    input_set_abs_params(tcm->input, ABS_MT_POSITION_Y, 0, tcm->max_y - 1, 0, 0);

    ret = input_mt_init_slots(tcm->input, MAX_FINGERS, INPUT_MT_DIRECT | INPUT_MT_DROP_UNUSED);
    if (ret)
        return ret;

    ret = input_register_device(tcm->input);
    if (ret)
        return ret;

    ret = devm_request_threaded_irq(dev, client->irq, NULL, syna_tcm_irq_handler,
                                    IRQF_TRIGGER_LOW | IRQF_ONESHOT,
                                    "synaptics_tcm", tcm);
    if (ret)
        return dev_err_probe(dev, ret, "Failed to request IRQ\n");

    msleep(50);
    syna_tcm_send_cmd(tcm, CMD_EXIT_DEEP_SLEEP, NULL, 0);
    msleep(30);
    syna_tcm_send_cmd(tcm, CMD_SET_DYNAMIC_CONFIG, no_doze, sizeof(no_doze));
    msleep(30);
    syna_tcm_send_cmd(tcm, CMD_ENABLE_REPORT, &report_id, 1);

    dev_info(dev, "Synaptics TCM I2C touchscreen probed (%ux%u)\n", tcm->max_x, tcm->max_y);
    return 0;
}

static const struct of_device_id syna_tcm_of_match[] = {
    { .compatible = "synaptics,tcm-i2c" },
    { }
};
MODULE_DEVICE_TABLE(of, syna_tcm_of_match);

static const struct i2c_device_id syna_tcm_id[] = {
    { "synaptics_tcm", 0 },
    { }
};
MODULE_DEVICE_TABLE(i2c, syna_tcm_id);

static struct i2c_driver syna_tcm_driver = {
    .driver = {
        .name = "synaptics_tcm_i2c",
        .of_match_table = syna_tcm_of_match,
    },
    .probe = syna_tcm_probe,
    .id_table = syna_tcm_id,
};
module_i2c_driver(syna_tcm_driver);

MODULE_DESCRIPTION("Synaptics TCM I2C Touchscreen Driver for Xiaomi Lavender");
MODULE_LICENSE("GPL");
