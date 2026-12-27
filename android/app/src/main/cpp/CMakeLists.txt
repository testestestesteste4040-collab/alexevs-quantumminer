cmake_minimum_required(VERSION 3.16)
project(qminer_android CXX C)
set(CMAKE_CXX_STANDARD 17)
set(ARCH "default" CACHE STRING "" FORCE)
set(D ${CMAKE_CURRENT_LIST_DIR}/../../../../../desktop)
add_subdirectory(${D}/third_party/RandomX ${CMAKE_BINARY_DIR}/randomx EXCLUDE_FROM_ALL)
add_library(alexevs_qminer SHARED jni_bridge.cpp ${D}/src/qminer_gui.cpp)
target_compile_definitions(alexevs_qminer PRIVATE QMINER_LIB=1)
target_include_directories(alexevs_qminer PRIVATE ${D}/third_party/RandomX/src ${D}/third_party)
target_link_libraries(alexevs_qminer PRIVATE randomx log)
# Mesmo -march da RandomX (armv8-a+crypto: AES/SHA por hardware + NEON) p/ o código do GUI/JNI,
# que antes compilava genérico. Não sobe p/ armv8.2: manter compatível com qualquer arm64 do APK.
target_compile_options(alexevs_qminer PRIVATE -march=armv8-a+crypto)
