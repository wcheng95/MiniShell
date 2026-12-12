cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(pwm)
include(elf_loader)
execute_process(COMMAND ${CMAKE_C_COMPILER} -print-libgcc-file-name
    OUTPUT_VARIABLE PWM_LIBGCC OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
set(ELF_LIBS "${PWM_LIBGCC} -Wl,-T,${CMAKE_CURRENT_SOURCE_DIR}/pwm.ld")
project_elf(pwm)
