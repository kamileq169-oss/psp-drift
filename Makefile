TARGET = SEATFREERIDE
OBJS = src/main.o src/game.o src/render.o src/model.o src/physics.o src/world.o \
       src/cars.o src/drift.o src/audio.o src/stream.o src/fx.o src/save.o

INCDIR =
CFLAGS = -O2 -G0 -Wall -ffast-math -fno-strict-aliasing -std=gnu99 -DSFR_PSP
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

LIBDIR =
LIBS = -lpspgu -lpspaudio -lpsppower -lpspfpu -lpspdisplay -lpspge -lpspctrl -lm
LDFLAGS =

EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = SEAT TOLEDO II - FREE RIDE
PSP_EBOOT_ICON = ICON0.PNG

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
