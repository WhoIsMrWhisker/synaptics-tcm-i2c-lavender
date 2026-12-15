obj-m += synaptics_tcm_i2c.o

KDIR ?= /lib/modules/$(shell uname -r)/build
PWD  := $(shell pwd)

all:
	$(MAKE) -C $(KDIR) M=$(PWD) modules

install:
	sudo mkdir -p /lib/modules/$(shell uname -r)/extra
	sudo cp synaptics_tcm_i2c.ko /lib/modules/$(shell uname -r)/extra/
	sudo depmod -a

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
