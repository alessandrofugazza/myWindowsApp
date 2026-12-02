cmake_minimum_required(VERSION 3.19)
project(myWindowsApp LANGUAGES CXX)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets Network)

qt_standard_project_setup()

set(CMAKE_AUTORCC ON)

qt_add_executable(myWindowsApp
    WIN32 MACOSX_BUNDLE
    main.cpp
    mainwindow.cpp
    mainwindow.h
    mainwindow.ui
    Helpers/buttonhelpers.h
    Helpers/buttonhelpers.cpp
    Helpers/supabasecredential.h
    Helpers/supabasecredential.cpp
    Helpers/chromebridge.h
    Helpers/chromebridge.cpp
    Helpers/imagematch.h
    Helpers/imagematch.cpp
    Models/studybutton.h
    Data/studybuttonrepository.h
    Data/studybuttonrepository.cpp
    resources.qrc
    # app.rc


)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set_source_files_properties(Helpers/imagematch.cpp PROPERTIES COMPILE_OPTIONS "-O2")
endif()

target_link_libraries(myWindowsApp
    PRIVATE
        Qt::Core
        Qt::Widgets
        Qt::Network
        Advapi32
)

install(TARGETS myWindowsApp
    BUNDLE  DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

qt_generate_deploy_app_script(
    TARGET myWindowsApp
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)
install(SCRIPT ${deploy_script})
