# Тесты обычных Qt-слоёв (src/core, src/client) на столе: настольный Qt,
# QtTest, MSVC - без WinRT, без моста и без телефона. Водитель -
# tests/qt/build-tests.cmd, описание и итоги - tests/qt/README.md.
#
# Почему так.
#   - core/ и client/ в приложении собираются обычным C++ (CompileAsWinRT=false,
#     src/app/sources.props): здесь - те же файлы, теми же масками (новый файл
#     в этих папках попадает в тесты сам, как и в проекты приложения), с тем же
#     принудительным pch_qt.h и теми же определениями (QT_NO_KEYWORDS, UNICODE,
#     NOMINMAX - build/qt.props).
#   - WaCore.dll - поддельная (fake/): core/wa/coreapi грузит «ядро» по имени
#     LoadLibraryW на столе, так что подделка проходит тот же путь, что
#     настоящее ядро в пакете, а тест говорит ей, что отвечать и какие события
#     слать. Сети нет.
#   - C++11. Новый MSVC младше /std:c++14 не умеет; поэтому три набора
#     (WA_TOOLSET, задаёт водитель):
#       msvc    VS2022 + Qt 5.9.9 msvc2015_64, /std:c++14 /permissive- - основной;
#       vs2013  компилятор VS2013 (cl 18.00 - тот же, что у v120_wp81) + Qt 5.9.9
#               msvc2013_64: ловит всё, чего нет у WP8.1-сборки (constexpr,
#               noexcept, ...), как сама сборка для телефона;
#       clang   clang-cl в режиме -std=c++11 с ошибками на расширения C++14/17 -
#               строгая проверка самого языка; заголовки и библиотеки - VS2013
#               (STL от VS2015 и новее сам написан на C++14) и Qt msvc2013_64.
#     Qt 5.6 на столе нет, поэтому пересечение 5.6/5.9 по-прежнему держит
#     WP8.1-сборка приложения (Qt 5.6.3).

cmake_minimum_required(VERSION 3.16)
project(WhatsAppQtHostTests LANGUAGES CXX)

get_filename_component(WA_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(WA_SRC "${WA_ROOT}/src")

set(WA_TOOLSET "msvc" CACHE STRING "msvc | vs2013 | clang")
if(WA_TOOLSET STREQUAL "vs2013" OR WA_TOOLSET STREQUAL "clang")
    set(_wa_default_qt "C:/Qt/Qt5.9.9/5.9.9/msvc2013_64")
else()
    set(_wa_default_qt "C:/Qt/Qt5.9.9/5.9.9/msvc2015_64")
endif()
set(WA_QT_DIR "${_wa_default_qt}" CACHE PATH "Desktop Qt kit (msvc*_64)")
if(NOT EXISTS "${WA_QT_DIR}/lib/cmake/Qt5Test/Qt5TestConfig.cmake")
    message(FATAL_ERROR "Qt kit with QtTest not found: ${WA_QT_DIR}")
endif()
find_package(Qt5 5.6 REQUIRED COMPONENTS Core Test PATHS "${WA_QT_DIR}/lib/cmake" NO_DEFAULT_PATH)
message(STATUS "Qt ${Qt5Core_VERSION} from ${WA_QT_DIR}, toolset ${WA_TOOLSET}, ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

# ----- язык и предупреждения -----

# Как QtDefines в build/qt.props, кроме QT_LARGEFILE_SUPPORT: его задаёт
# qconfig.h настольных наборов, и повтор - лишь предупреждение C4005.
add_compile_definitions(QT_NO_KEYWORDS NOMINMAX UNICODE _UNICODE)
add_compile_options(/W3 /EHsc)
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    # clang-cl: строгий C++11 для своего кода; заголовки Qt и MSVC - системные
    # (CMake подключает Qt через -imsvc), их расширения не в счёт.
    # QSKIP("...") Qt 5 - вариадический макрос без второго аргумента: это
    # устройство макроса Qt, а не наш код.
    add_compile_options(/utf-8 "/clang:-std=c++11"
                        -Werror=c++14-extensions -Werror=c++17-extensions -Werror=c++20-extensions
                        -Wno-variadic-macro-arguments-omitted -Wno-unused-command-line-argument)
elseif(MSVC_VERSION GREATER_EQUAL 1910)
    # Новый MSVC: самый ранний доступный стандарт и строгий разбор. /utf-8 -
    # как в UWP-проекте приложения (QStringLiteral с кириллицей).
    add_compile_options(/std:c++14 /permissive- /Zc:__cplusplus /utf-8)
    # Заголовки Qt 5.9 (QT_MAKE_CHECKED_ARRAY_ITERATOR) зовут stdext::checked_array_iterator,
    # который новый STL объявил устаревшим: шум не из нашего кода.
    add_compile_definitions(_SILENCE_STDEXT_ARR_ITERS_DEPRECATION_WARNING)
elseif(MSVC_VERSION LESS 1900)
    # VS2013: как v120_wp81 - UTF-8 с BOM, широкие литералы; ключей языка нет.
    message(STATUS "VS2013 compiler: the WP8.1 C++11 subset")
endif()

# ----- слои приложения -----

file(GLOB_RECURSE WA_LAYER_SOURCES CONFIGURE_DEPENDS "${WA_SRC}/core/*.cpp" "${WA_SRC}/client/*.cpp")
file(GLOB_RECURSE WA_LAYER_HEADERS CONFIGURE_DEPENDS "${WA_SRC}/core/*.h" "${WA_SRC}/client/*.h")
add_library(wa_layers STATIC ${WA_LAYER_SOURCES} ${WA_LAYER_HEADERS} "${WA_SRC}/pch_qt.h" "${WA_SRC}/common/trace.h")
set_target_properties(wa_layers PROPERTIES AUTOMOC ON)
target_include_directories(wa_layers PUBLIC
    "${WA_SRC}" "${WA_SRC}/common" "${WA_SRC}/core" "${WA_SRC}/client" "${WA_ROOT}/native/WaCore/include")
# Как ForcedIncludeFiles=pch_qt.h в sources.props.
target_compile_options(wa_layers PRIVATE /FIpch_qt.h)
target_link_libraries(wa_layers PUBLIC Qt5::Core)

# ----- поддельное ядро -----

add_library(WaCore SHARED fake/fakecore.cpp fake/fakecore.h)
target_include_directories(WaCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/fake" "${WA_ROOT}/native/WaCore/include")
# Qt рядом с тестами: запускаются и без PATH (двойным щелчком, из отладчика).
add_custom_command(TARGET WaCore POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:Qt5::Core>" "$<TARGET_FILE:Qt5::Test>" "$<TARGET_FILE_DIR:WaCore>")

# Настоящие LovitWebP.dll и LovitLottie.dll для стола (native/build.cmd,
# native/out/desktop-x64) - рядом с тестами, если собраны: core/media/lovit
# грузит их по имени, как в пакете. Нет - tst_stickeranim пропускает
# проверки с настоящими библиотеками.
foreach(_wa_lovit LovitWebP LovitLottie)
    set(_wa_dll "${WA_ROOT}/native/out/desktop-x64/${_wa_lovit}.dll")
    if(EXISTS "${_wa_dll}")
        add_custom_command(TARGET WaCore POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_wa_dll}" "$<TARGET_FILE_DIR:WaCore>")
    else()
        message(STATUS "${_wa_lovit}.dll for the desktop is not built: real-library checks are skipped")
    endif()
endforeach()

# ----- тесты -----

add_library(wa_testsupport STATIC support/listmirror.cpp support/listmirror.h support/fake.h support/testutil.h)
set_target_properties(wa_testsupport PROPERTIES AUTOMOC ON)
target_include_directories(wa_testsupport PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(wa_testsupport PUBLIC wa_layers WaCore Qt5::Test)

enable_testing()

function(wa_test name)
    add_executable(${name} ${name}.cpp)
    set_target_properties(${name} PROPERTIES AUTOMOC ON)
    target_link_libraries(${name} PRIVATE wa_testsupport)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 180)
endfunction()

wa_test(tst_json)
wa_test(tst_formats)
wa_test(tst_markup)
wa_test(tst_names)
wa_test(tst_settings)
wa_test(tst_log)
wa_test(tst_qrcode)
wa_test(tst_waclient)
wa_test(tst_avatarcache)
wa_test(tst_chatlistmodel)
wa_test(tst_contactlistmodel)
wa_test(tst_session)
wa_test(tst_unzip)
wa_test(tst_stickeranim)
wa_test(tst_imagesize)
wa_test(tst_mediastream)
wa_test(tst_mediaview)
wa_test(tst_chatsend)
# Ревью ui2: панель стикеров отправляет только касанием - проверяется
# разметка src/app/pages/ChatPage.xaml (XAML здесь не запустить).
target_compile_definitions(tst_chatsend PRIVATE "WA_SRC_DIR=\"${WA_SRC}\"")
# соединение: уведомления, присутствие и «прочитано»
wa_test(tst_notify)
wa_test(tst_presence)
# действия: обёртки ядра (очередь отправки, передачи, профиль, стикеры)
wa_test(tst_coreactions)

# ui1: окно переписки, поиск, медиа чата, сведения
wa_test(tst_messagemodel)
wa_test(tst_chatsession)
wa_test(tst_chatmedia)
wa_test(tst_searchview)
wa_test(tst_chatinfo)

# ui2: свой профиль (стикеры, ход передач, звонок и общие группы - в
# tst_chatsend, tst_messagemodel, tst_chatinfo, tst_presence)
wa_test(tst_profileview)
