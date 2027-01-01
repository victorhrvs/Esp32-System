cmake_minimum_required(VERSION 3.16)

# Diretórios modulares do sistema (arquitetura em camadas + apps isolados)
set(EXTRA_COMPONENT_DIRS
    "apps"
    "components/core"
    "components/services"
    "components/drivers"
    "components/bench"
    "components"
)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(esp32s3_system)
