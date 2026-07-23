ARCH            := arm
CROSS_COMPILE   := arm-linux-gnueabihf-

obj-m           := button_driver.o

KDIR := /home/luan/BBG_KERNEL/ti_kernel
PWD             := $(shell pwd)

all: modules

modules:
	$(MAKE) -C $(KDIR) M=$(PWD) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) modules

copy:
	scp button_driver.ko debian@192.168.7.2:/home/debian/

copy_dtb:
	$(MAKE) -C $(KDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) am335x-boneblack-uboot-univ.dtb
	scp $(KDIR)/arch/arm/boot/dts/am335x-boneblack-uboot-univ.dtb debian@192.168.7.2:/home/debian/

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) clean

.PHONY: all modules copy copy_dtb clean