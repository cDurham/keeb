I2C_DRIVER_REQUIRED = yes
COMMON_VPATH += $(DRIVER_PATH)/led/issi
SRC += leds.c
OPT_DEFS += -fomit-frame-pointer
