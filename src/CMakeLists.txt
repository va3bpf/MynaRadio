cmake_minimum_required(VERSION 3.20)
project(bt9000 C ASM)
set(CMAKE_C_STANDARD 11)
file(GLOB SRC CONFIGURE_DEPENDS app/*.c drivers/*.c startup/*.c ui/*.c codeplug/*.c services/*.c)
file(GLOB DMR CONFIGURE_DEPENDS dmr/*.c)
list(FILTER DMR EXCLUDE REGEX "dmr_rx.c$")                   # the first DMR receiver, through the ADC: only for the PC tests
file(GLOB MODES CONFIGURE_DEPENDS modes/*.c)
file(GLOB FONTS CONFIGURE_DEPENDS ui/fonts/*.c)
file(GLOB RTOS freertos/*.c freertos/portable/*.c)
add_executable(bt9000 ${SRC} ${DMR} ${MODES} ${FONTS} ${RTOS})
target_include_directories(bt9000 PRIVATE app drivers dmr modes ui codeplug services config freertos/include freertos/portable ${CMAKE_BINARY_DIR})
set(CPU -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard)
target_compile_options(bt9000 PRIVATE ${CPU} -Os -g3 "-ffile-prefix-map=${CMAKE_SOURCE_DIR}/=" -ffunction-sections -fdata-sections -fno-common)
set_source_files_properties(${DMR} PROPERTIES COMPILE_OPTIONS "-O3;-funroll-loops;-ffast-math")
set_source_files_properties(dmr/ambe_enc.c dmr/ambe_dec.c dmr/ambe_parms.c dmr/ambe_frame.c dmr/dmr_l2.c dmr/dmr_call.c dmr/ctcss.c PROPERTIES COMPILE_OPTIONS "-O2;-ffast-math")   # -O3 takes too much stack, and too much of the fast flash
set_source_files_properties(${MODES} PROPERTIES COMPILE_OPTIONS "-O2;-ffast-math")
set_source_files_properties(modes/modes_front.c modes/modes_rx.c modes/modes_tx.c PROPERTIES COMPILE_OPTIONS "-O2;-ffast-math;-Wall;-Wextra;-Werror")
set_source_files_properties(${SRC} PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra;-Werror")
set_source_files_properties(services/afsk.c services/orbit.c PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra;-Werror;-Os;-ffast-math")
set_source_files_properties(drivers/wire.c drivers/size.c PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra;-Werror;-O3")   # 96,000 interrupts a second
target_link_options(bt9000 PRIVATE ${CPU} -nostartfiles --specs=nano.specs --specs=nosys.specs
  -T${CMAKE_SOURCE_DIR}/startup/linker.ld -Wl,--gc-sections -Wl,-Map=bt9000.map -Wl,--print-memory-usage -Wl,--no-warn-rwx-segments)
target_link_libraries(bt9000 PRIVATE m)
set_target_properties(bt9000 PROPERTIES SUFFIX .elf LINK_DEPENDS ${CMAKE_SOURCE_DIR}/startup/linker.ld)
add_custom_command(TARGET bt9000 POST_BUILD
  COMMAND ${CMAKE_OBJCOPY} -O binary --gap-fill 0xFF bt9000.elf bt9000.bin)

# The flashing program: tools/radio.py sends it into the RAM.
file(GLOB FLASHER CONFIGURE_DEPENDS flasher/*.c)
add_executable(flasher ${FLASHER} ui/gfx.c drivers/lcd.c ui/fonts/roboto16.c ui/fonts/roboto38.c)
target_include_directories(flasher PRIVATE flasher ui drivers config freertos/include freertos/portable)
target_compile_options(flasher PRIVATE ${CPU} -Os -g3 "-ffile-prefix-map=${CMAKE_SOURCE_DIR}/=" -ffunction-sections -fdata-sections -fno-common -Wall -Wextra -Werror)
target_link_options(flasher PRIVATE ${CPU} -nostartfiles --specs=nano.specs --specs=nosys.specs
  -T${CMAKE_SOURCE_DIR}/flasher/linker.ld -Wl,--gc-sections -Wl,--print-memory-usage -Wl,--no-warn-rwx-segments)
set_target_properties(flasher PROPERTIES SUFFIX .elf LINK_DEPENDS ${CMAKE_SOURCE_DIR}/flasher/linker.ld)
add_custom_command(TARGET flasher POST_BUILD COMMAND ${CMAKE_OBJCOPY} -O binary flasher.elf flasher.bin)
