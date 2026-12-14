cmake_minimum_required(VERSION 3.25)
project(OSSIM C)

find_package(Threads REQUIRED)

set(CMAKE_C_STANDARD 11)

add_compile_options(-Wall -Wextra -Wno-unused-parameter)

add_executable(ossim ossim.c queue.c scheduler.c virtmem.c)
target_link_libraries(ossim PRIVATE Threads::Threads)

add_executable(application application.c burst_queue.c)

# ---------------------------------------------------------------------------
# Alvo "archive": cria build/entrega.zip com o relatorio na raiz e o codigo,
# documentacao e cenarios dentro da pasta codigo/. E este zip que os alunos
# devem entregar.
#
#   cmake -S . -B build
#   cmake --build build --target archive     # -> build/entrega.zip
#
# O nome e a pasta do zip sao configuraveis:
#
#   cmake -S . -B build -DOSSIM_ARCHIVE_NAME=outro.zip -DOSSIM_ARCHIVE_DIR=/tmp
# ---------------------------------------------------------------------------

set(OSSIM_ARCHIVE_NAME "entrega.zip" CACHE STRING "Nome do ficheiro criado pelo alvo archive")
set(OSSIM_ARCHIVE_DIR "${CMAKE_BINARY_DIR}" CACHE PATH "Pasta onde o alvo archive cria o zip")

file(GLOB OSSIM_ARCHIVE_ROOT CONFIGURE_DEPENDS RELATIVE "${CMAKE_SOURCE_DIR}"
        "${CMAKE_SOURCE_DIR}/*.c"
        "${CMAKE_SOURCE_DIR}/*.h"
        "${CMAKE_SOURCE_DIR}/*.csv"
        "${CMAKE_SOURCE_DIR}/*.sh"
        "${CMAKE_SOURCE_DIR}/*.md")

set(OSSIM_ARCHIVE_CODE_FILES "${CMAKE_SOURCE_DIR}/CMakeLists.txt")
foreach(archive_file IN LISTS OSSIM_ARCHIVE_ROOT)
    if(NOT archive_file STREQUAL "relatorio.md")
        list(APPEND OSSIM_ARCHIVE_CODE_FILES "${CMAKE_SOURCE_DIR}/${archive_file}")
    endif()
endforeach()

set(OSSIM_ARCHIVE_STAGE_DIR "${CMAKE_BINARY_DIR}/.ossim-archive-staging")

add_custom_target(archive
        COMMAND ${CMAKE_COMMAND} -E make_directory "${OSSIM_ARCHIVE_DIR}"
        COMMAND ${CMAKE_COMMAND} -E rm -rf "${OSSIM_ARCHIVE_STAGE_DIR}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${OSSIM_ARCHIVE_STAGE_DIR}/codigo"
        COMMAND ${CMAKE_COMMAND} -E copy ${OSSIM_ARCHIVE_CODE_FILES} "${OSSIM_ARCHIVE_STAGE_DIR}/codigo"
        COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/relatorio.md" "${OSSIM_ARCHIVE_STAGE_DIR}/relatorio.md"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/scenarios" "${OSSIM_ARCHIVE_STAGE_DIR}/codigo/scenarios"
        COMMAND ${CMAKE_COMMAND} -E chdir "${OSSIM_ARCHIVE_STAGE_DIR}"
        ${CMAKE_COMMAND} -E tar cf "${OSSIM_ARCHIVE_DIR}/${OSSIM_ARCHIVE_NAME}" --format=zip --
        relatorio.md codigo
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
        COMMENT "A criar ${OSSIM_ARCHIVE_DIR}/${OSSIM_ARCHIVE_NAME}"
        VERBATIM)