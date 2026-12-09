cmake_minimum_required(VERSION 3.22.0)

set(CONF_FILE "${CMAKE_CURRENT_SOURCE_DIR}/prj.conf")

include("${SdkRootDirPath}/cmake/extension/mcux.cmake")

project(
  host_cdc_bm
  LANGUAGES
    "ASM"
    "C"
    "CXX"
  PROJECT_BOARD_PORT_PATH "${board_root}/${board}/usb_examples/usb_host_cdc/bm"
)

include("${SdkRootDirPath}/CMakeLists.txt")

mcux_add_iar_configuration(
  LD "--semihosting"
)

mcux_add_include(
  BASE_PATH "${CMAKE_CURRENT_SOURCE_DIR}"
  INCLUDES "."
)

mcux_add_macro(
  CC "-DUSB_STACK_BM -DDEBUG_CONSOLE_TRANSFER_NON_BLOCKING"
)

mcux_add_mdk_configuration(
  LD "--library_type=microlib"
)

mcux_add_source(
  BASE_PATH "${CMAKE_CURRENT_SOURCE_DIR}"
  SOURCES
    "app.c"
    "app.h"
    "host_cdc.c"
    "host_cdc.h"
    "secure_job.c"
    "secure_job.h"
    "developer_public_key.h"
)

include("${SdkRootDirPath}/${board_root}/${board}/usb_examples/usb_host_cdc/bm/reconfig.cmake" OPTIONAL)

mcux_convert_binary(
  BINARY "${APPLICATION_BINARY_DIR}/${MCUX_SDK_PROJECT_NAME}.bin"
)
