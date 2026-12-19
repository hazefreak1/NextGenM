# Builds the NextGenM PS5 payload (nextgenm.elf) with the open-source
# ps5-payload-sdk: https://github.com/ps5-payload-dev/sdk
#
#   export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
#   make                 # baut nextgenm.elf
#   make test PS5_HOST=192.168.1.50   # schickt es an den Payload-Loader (Port 9021)
#
# Layout follows the SDK's samples/hello_world. Not yet built against a real
# SDK install or run on a console – see README.md.

PS5_HOST ?= ps5
PS5_PORT ?= 9021

ifdef PS5_PAYLOAD_SDK
    include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk
else
    $(error PS5_PAYLOAD_SDK is undefined)
endif

ELF := nextgenm.elf
CORE := ../../core
MENU_ELF := ngm_ingame_menu.elf
MENU_OBJ := ngm_ingame_menu.o
MENU_CC ?= clang-18
MENU_LD ?= ld.lld-18
MENU_CFLAGS := -target x86_64-pc-freebsd12-elf -std=c99 -O2 -Wall -Wextra -Werror \
               -ffreestanding -fPIC -fno-builtin -fno-stack-protector -mno-red-zone \
               -fno-unwind-tables -fno-asynchronous-unwind-tables
SRCS := main.c game_ps5.c gta6_ped.c ngm_menu_loader.c menu_blob.S \
        $(CORE)/src/ngm_protocol.c $(CORE)/src/ngm_net.c $(CORE)/src/ngm_client.c \
        $(CORE)/src/ngm_serverlist.c $(CORE)/src/ngm_menu.c $(CORE)/src/ngm_loco.c \
        $(CORE)/src/ngm_drive.c $(CORE)/src/ngm_sha256.c $(CORE)/src/ngm_value.c $(CORE)/src/ngm_script.c $(CORE)/src/ngm_crypto.c $(CORE)/src/ngm_ipc.c
LUA := $(wildcard ../../vendor/lua/*.c)
LUA_OBJS := $(patsubst ../../vendor/lua/%.c,lua/%.o,$(LUA))

CFLAGS := -std=gnu99 -O2 -Wall -Wno-unreachable-code-generic-assoc -I$(CORE)/include -I../../vendor/lua -D_DEFAULT_SOURCE -DNGM_PS5=1
# Lua 5.4.7 (client scripts): unchanged sources, built quietly
LUA_CFLAGS := -std=gnu99 -O2 -w -I../../vendor/lua -include ../../vendor/lua_ngm.h
LDLIBS := -lSceSystemService -lSceUserService

all: $(ELF)

$(MENU_OBJ): ngm_ingame_menu.c ngm_menu_bridge.h
	$(MENU_CC) $(MENU_CFLAGS) -c -o $@ $<

$(MENU_ELF): $(MENU_OBJ)
	$(MENU_LD) -shared -Bsymbolic --no-undefined -z max-page-size=0x4000 -e ngm_menu_module_entry -o $@ $<
	@if readelf -r $@ | grep 'R_X86_64_' | grep -vE 'R_X86_64_(RELATIVE|NONE)'; then echo "unsupported menu ELF relocation"; exit 1; fi

lua/%.o: ../../vendor/lua/%.c
	@mkdir -p lua
	$(CC) $(LUA_CFLAGS) -c -o $@ $<

$(ELF): $(SRCS) $(LUA_OBJS) $(MENU_ELF)
	$(CC) $(CFLAGS) -o $@ $(SRCS) $(LUA_OBJS) $(LDLIBS)

clean:
	rm -f $(ELF) $(MENU_ELF) $(MENU_OBJ)
	rm -rf lua

test: $(ELF)
	$(PS5_DEPLOY) -h $(PS5_HOST) -p $(PS5_PORT) $^

.PHONY: all clean test
