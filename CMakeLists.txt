cmake_minimum_required(VERSION 3.20)
project(SemaforoInteligente C)

if(MSVC)
    message(FATAL_ERROR "MSVC nao e suportado (o projeto usa pthreads). Use MinGW-w64 no Windows.")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

add_compile_options(-Wall -Wextra -Wpedantic)

if(WIN32)
    # funcoes POSIX que faltam no MinGW (rand_r)
    add_compile_options("SHELL:-include \"${CMAKE_CURRENT_SOURCE_DIR}/compat/win32_compat.h\"")
endif()

# Nucleo do mini SO, comum aos dois programas
set(FONTES
    src/main.c
    src/aleatorio.c
    src/atuador.c
    src/carro.c
    src/cenario.c
    src/cli.c
    src/config.c
    src/controlador.c
    src/display.c
    src/estado.c
    src/fila_eventos.c
    src/gerador_carros.c
    src/logger.c
    src/seguranca.c
    src/sensor.c
)

# Programa principal: janela grafica (no Windows, sem console)
if(WIN32)
    add_executable(semaforo_grafico ${FONTES} src/grafico.c)
    target_include_directories(semaforo_grafico PRIVATE include)
    target_compile_definitions(semaforo_grafico PRIVATE SEMAFORO_GRAFICO)
    set_target_properties(semaforo_grafico PROPERTIES WIN32_EXECUTABLE TRUE)
    target_link_libraries(semaforo_grafico PRIVATE Threads::Threads d3d11 d3dcompiler dxguid)
    # copia a DLL de threads para o programa abrir tambem fora do CLion
    if(MINGW)
        get_filename_component(MINGW_BIN "${CMAKE_C_COMPILER}" DIRECTORY)
        if(EXISTS "${MINGW_BIN}/libwinpthread-1.dll")
            add_custom_command(TARGET semaforo_grafico POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                        "${MINGW_BIN}/libwinpthread-1.dll" "$<TARGET_FILE_DIR:semaforo_grafico>"
                VERBATIM)
        endif()
    endif()
else()
    # Linux: mesma cena, desenhada com X11 + OpenGL
    set(OpenGL_GL_PREFERENCE LEGACY)
    find_package(X11)
    find_package(OpenGL)
    if(X11_FOUND AND OPENGL_FOUND)
        add_executable(semaforo_grafico ${FONTES} src/grafico.c src/janela_x11.c)
        target_include_directories(semaforo_grafico PRIVATE include ${X11_INCLUDE_DIR} ${OPENGL_INCLUDE_DIR})
        target_compile_definitions(semaforo_grafico PRIVATE SEMAFORO_GRAFICO)
        target_link_libraries(semaforo_grafico PRIVATE Threads::Threads ${OPENGL_gl_LIBRARY} ${X11_LIBRARIES} m)
    else()
        message(WARNING "X11/OpenGL nao encontrados: semaforo_grafico nao sera criado")
    endif()
endif()

# Versao de terminal com menu textual (exigida pelo enunciado; roda no Linux)
add_executable(semaforo ${FONTES})
target_include_directories(semaforo PRIVATE include)
target_link_libraries(semaforo PRIVATE Threads::Threads)

# Alvos de execucao: rodam na raiz do projeto (onde estao config/ e logs/) em qualquer IDE
add_custom_target(run_terminal COMMAND semaforo
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" USES_TERMINAL VERBATIM)
if(TARGET semaforo_grafico)
    add_custom_target(run_grafico COMMAND semaforo_grafico
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" VERBATIM)
endif()
