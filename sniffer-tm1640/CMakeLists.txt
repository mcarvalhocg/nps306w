cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(sniffer_tm1640 C CXX ASM)
set(CMAKE_C_STANDARD 11)
# Desliga a interface de Reset (vira CDC puro -> o nome vai direto na porta COM).
# Precisa ser variavel de CMake, definida ANTES do pico_sdk_init.
set(PICO_STDIO_USB_ENABLE_RESET_VIA_VENDOR_INTERFACE 0)
set(PICO_ENABLE_USB_RESET_VIA_VENDOR_INTERFACE 0)
pico_sdk_init()
add_executable(sniffer-tm1640 main.c)
target_link_libraries(sniffer-tm1640 pico_stdlib)
# Nome que aparece no Gerenciador de Dispositivos e no seletor de porta do Chrome.
# Sem a interface de Reset, o Pico vira CDC puro e o nome vai direto na porta COM.
target_compile_definitions(sniffer-tm1640 PRIVATE
    USBD_PRODUCT="NPS306W"
    USBD_MANUFACTURER="Rubeus"
)
pico_enable_stdio_usb(sniffer-tm1640 1)
pico_enable_stdio_uart(sniffer-tm1640 0)
pico_add_extra_outputs(sniffer-tm1640)
