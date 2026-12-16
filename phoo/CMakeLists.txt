cmake_minimum_required(VERSION 3.19)

project(phoo VERSION 0.1 LANGUAGES CXX)

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(DWYCO_CONFDIR phoo_cmake)
set(PHOO_VERSION "4.430")
set(PHOO_VERSION_NAME ${PHOO_VERSION})
set(PHOO_VERSION_CODE 2000152)
set(QT_ANDROID_TARGET_SDK_VERSION 36)
if (ANDROID)
    include(${ANDROID_SDK_ROOT}/android_openssl/android_openssl.cmake)
    include(ExternalProject)
endif()
include(${CMAKE_CURRENT_SOURCE_DIR}/../${DWYCO_CONFDIR}/conf.cmake)
include(subdirs.cmake)
include_directories(
    .
    ../bld/dwcls
    ../bld/qt-qml-models
    ../bld/qt-supermacros
    ../bld/qt6drv
)
if(UNIX AND NOT APPLE AND NOT ANDROID)
    include_directories(../bld/v4lcap)
endif()

if(DWYCO_TOXCORE)
    add_compile_definitions(DWYCO_TOXCORE)
endif()

add_compile_definitions(NO_BUILDTIME)
add_compile_definitions(BUILDTIME="${PHOO_VERSION}")
add_compile_definitions($<$<CONFIG:Debug>:DWYCO_DEBUG>)


if(APPLE)
	add_compile_definitions(MAC_CLIENT)
	#add_compile_definitions(MACOS_EMOJI_CRASH_HACK)
endif()

set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Quick)
qt_standard_project_setup(REQUIRES 6.8)
#find_package(QT NAMES Qt6  REQUIRED COMPONENTS Network)
find_package(Qt6 REQUIRED COMPONENTS Network)
#find_package(QT NAMES Qt6 REQUIRED COMPONENTS Multimedia)
find_package(Qt6 REQUIRED COMPONENTS Multimedia)

find_package(Qt6 REQUIRED COMPONENTS Core Gui StateMachine QuickControls2 Concurrent MultimediaWidgets Widgets)

# Qt6 BUG in multi-abi android builds: the execute_process thing is only done
# for the main abi being built. the other 3 abi's end up with empty QT_VERSION
# strings. so we just hard code it for now.
if(ANDROID)
   set(QT_VERSION "6.12.0")
else()
execute_process(COMMAND ${QT_QMAKE_EXECUTABLE} -query QT_VERSION OUTPUT_VARIABLE QT_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE)
endif()

# Define a preprocessor macro with the Qt version
add_compile_definitions(QT_VERSION_STRING="${QT_VERSION}")

# this needs a re-think, possibly a command to copy the androidinst3 file, then
# populate it with the java stuff would work. then change the package_source_dir to
# be the created folder. this could help us avoid the .gitignore mickey-mouse in the androidinst3
# dir. might look into a special cmake file
# that just does an install as well.
# java sources in ../bld/android/com/dwyco are copied to androidinst3 at
# build time (via the androidjava target) so editing a java file only
# triggers a re-copy + repackage, not a full reconfigure.
if(ANDROID)
set(DWYCO_JAVA_SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../bld/android/com/dwyco)
set(DWYCO_JAVA_DST_DIR ${CMAKE_CURRENT_SOURCE_DIR}/androidinst3/src/com/dwyco)
file(GLOB_RECURSE DWYCO_JAVA_SOURCES ${DWYCO_JAVA_SRC_DIR}/*.java)
set(DWYCO_JAVA_OUTPUTS)
foreach(_src IN LISTS DWYCO_JAVA_SOURCES)
    file(RELATIVE_PATH _rel ${DWYCO_JAVA_SRC_DIR} ${_src})
    set(_dst ${DWYCO_JAVA_DST_DIR}/${_rel})
    add_custom_command(
        OUTPUT ${_dst}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_src} ${_dst}
        DEPENDS ${_src}
        COMMENT "Copying ${_rel} to androidinst3"
    )
    list(APPEND DWYCO_JAVA_OUTPUTS ${_dst})
endforeach()
add_custom_target(androidjava DEPENDS ${DWYCO_JAVA_OUTPUTS})
file(COPY ../../deploy-phoo-android/google-services.json DESTINATION ${CMAKE_CURRENT_SOURCE_DIR}/androidinst3/)
endif()


set(SRCS
 main.cpp 

    ccmodel.cpp 
    discomodel.cpp 
    dwyco_top.cpp 
    dwyco_new_msg.cpp 
    joinlogmodel.cpp 
    pfx.cpp 

    msgpv.cpp 
    simpledirmodel.cpp 
    ssmap.cpp 
    dwycoimageprovider.cpp 
    notificationclient.cpp 
    profpv.cpp 
    dwquerybymember.cpp 
    dvp.cpp 
    ct.cpp 
    callsm.cpp 
    chatlistmodel.cpp 
    dwycoprofilepreviewprovider.cpp 
    dwyco_tox_avatar_provider.cpp
    convmodel.cpp 
    getinfo.cpp 
    ignoremodel.cpp 
    qlimitedbuffer.cpp 
    resizeimage.cpp 
    simple_user_list.cpp 
    ctlist.cpp
    dwycovideopreviewprovider.cpp
    toxfriendmodel.cpp
    syncmodel.cpp
    msgrawmodel.cpp
    msgproxymodel.cpp
)

if(NOT ANDROID AND NOT IOS)
    list(APPEND SRCS trayicon.cpp)
endif()

qt_add_resources(SRCS
    dwyco.qrc
    icons.qrc
)

if(APPLE)
    set(MACOSX_BUNDLE_ICON_FILE "greenguy.icns")
set(app_icon "${CMAKE_CURRENT_SOURCE_DIR}/greenguy.icns")
set_source_files_properties(${app_icon} PROPERTIES
    MACOSX_PACKAGE_LOCATION "Resources"
)
endif()

qt_add_executable(phoo
    MACOSX_BUNDLE ${app_icon}
   ${SRCS}
   callsm_objs.h # need this so automoc can find this header-only q_object


)

if (ANDROID)
    #include(/Users/dwight/Library/Android/Sdk/android_openssl/android_openssl.cmake)
    #add_android_openssl_libraries(phoo)
endif()

if(ANDROID)
    add_dependencies(phoo androidjava)
endif()

#qt_add_ios_ffmpeg_libraries(phoo)


qt_import_plugins(phoo
    EXCLUDE_BY_TYPE qmltooling
)

qt_add_qml_module(phoo
    URI dwyco
    VERSION 1.0
# WARNING: without this option, it prepends
# some stupid ass "qt/qml/phoo_app" to all the
# resource paths
    NO_RESOURCE_TARGET_PATH
    QML_FILES
    main.qml
        SimpleChatBox.qml
        SimpDir.qml
        ProfileDialog.qml
        ProfileView.qml
        ProfileUpdateDialog.qml
        #DeclarativeCamera.qml
        #PhotoPreview.qml
        #PhotoCaptureControls.qml
        CameraButton.qml
        MsgView.qml
        PublicChat.qml
        IgnoreListDialog.qml
        ChatList.qml
        AdminBrowse.qml
        UserActionMenu.qml
        ConvList.qml
        ForwardToList.qml
        PINDialog.qml
        PINChangeDialog.qml
        PicPreview.qml
        SimpleToolbar.qml
        CircularImage2.qml
        ToxBadge.qml
        CQRes.qml
        ConvToolButton.qml
        MultiSelectToolbar.qml
        About.qml
        DSettings.qml
        FName.qml
        MsgReport.qml
        FileChip.qml
        SendProgressOverlay.qml
        TransferToolButton.qml
        Warning.qml
        TextFieldX.qml
        TextEditingBar.qml
        VidCamPreview.qml
        CallButtons.qml
        DwycoVidRec.qml
        VidView.qml
        AppDrawer.qml
        AppDrawerForm.ui.qml
        SimpleMsgBrowse.qml
        VidCall.qml
        VidCallForm.ui.qml
        CallButtonLink.qml
        TipButton.qml
        +vgqt/VidCamPreview.qml
        #SimpleGroupChat.qml
        SimpleTagMsgBrowse.qml
        GridToggle.qml
        +desktop/GridToggle.qml
        BareChatList.qml
        +desktop/PublicChat.qml
        MsgReview.qml
        DevGroup.qml
        BareConvList.qml
        +desktop/BareConvList.qml
        SendMulti.qml
        Reindex.qml
        RestoreAutoBackup.qml
        MessageYN.qml
        SimpleTrashBrowse.qml
        ToxPage.qml
        ToxAcct.qml
        ResponsiveRow.qml
        CollapsibleSection.qml
        PulseLoader.qml
        MsgViewMenu.qml
        MsgViewMenuTrash.qml
           RESOURCES
           images/toolbutton.png
           images/toolbutton.sci

)

set(androidlibs
    ${CMAKE_CURRENT_SOURCE_DIR}/../phoo_dynbld/build/${ANDROID_ABI}/libdwyco_jni.so
)
# Qt for iOS sets MACOSX_BUNDLE_GUI_IDENTIFIER automatically since Qt 6.1.
# If you are developing for iOS or macOS you should consider setting an
# explicit, fixed bundle identifier manually though.
if(IOS)
    set(INFOPLIST ${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.cmake.ios)
else()
    set(INFOPLIST ${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.mac)
endif()

set_target_properties(phoo PROPERTIES
    MACOSX_BUNDLE_GUI_IDENTIFIER com.dwyco.phoo
    MACOSX_BUNDLE_BUNDLE_VERSION "1.0.0"
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    MACOSX_BUNDLE_INFO_PLIST ${INFOPLIST}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
    QT_ANDROID_PACKAGE_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/androidinst3
    QT_ANDROID_TARGET_SDK_VERSION 36
    QT_ANDROID_COMPILE_SDK_VERSION "android-36"

)
set_property(TARGET phoo APPEND PROPERTY QT_ANDROID_EXTRA_LIBS "${androidlibs}")
set_target_properties(phoo PROPERTIES
 #QT_ANDROID_EXTRA_LIBS "${androidlibs}"
 QT_ANDROID_VERSION_NAME ${PHOO_VERSION_NAME}
 QT_ANDROID_VERSION_CODE ${PHOO_VERSION_CODE}

)

set(BASELIBS
    toxd
    cdc32
    vc
    crypto8
    dwcls
    gsm
    kazlib
    ppm
    pgm
 #   zlib
    theora.1.2.x
    speex
    libvorbis-1.3.7
    ogg
    jenkins
    uv
    jhead
    miniupnpc
    qt6drv
    qt-qml-models
    Qt6::Quick
    Qt6::Network
    Qt6::Multimedia
    Qt6::QuickControls2
Qt6::Concurrent
Qt6::StateMachine
)

if(ANDROID)
    target_link_libraries(phoo PRIVATE
        qt-qml-models
        qt6drv
	jhead
        ${CMAKE_CURRENT_SOURCE_DIR}/../phoo_dynbld/build/${CMAKE_ANDROID_ARCH_ABI}/libdwyco_jni.so
        Qt6::Quick
        Qt6::Network
        Qt6::Multimedia
        Qt6::QuickControls2
	Qt6::Concurrent
        Qt6::StateMachine
    )
endif()

# if(ANDROID)
#     ExternalProject_Add(phoo_dynbld_ext
#         SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../phoo_dynbld
#         CMAKE_ARGS
#             -DCMAKE_TOOLCHAIN_FILE=${ANDROID_NDK}/build/cmake/android.toolchain.cmake
#             -DANDROID_ABI=${ANDROID_ABI}
#             -DANDROID_PLATFORM=${ANDROID_PLATFORM}
#             -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
#             -DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}
#             -DCMAKE_LIBRARY_OUTPUT_DIRECTORY=${CMAKE_CURRENT_SOURCE_DIR}/../phoo_dynbld/build/${ANDROID_ABI}
#         BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR>
#         INSTALL_COMMAND ""
#         BUILD_BYPRODUCTS ${CMAKE_CURRENT_SOURCE_DIR}/../phoo_dynbld/build/${ANDROID_ABI}/libdwyco_jni.so
#     )
#     add_dependencies(phoo phoo_dynbld_ext)
# endif()

if(UNIX AND NOT ANDROID AND NOT APPLE)
target_link_libraries(phoo
    PRIVATE
   ${BASELIBS}
   Qt6::Widgets
    -ldl
)
if(DWYCO_TOXCORE)
target_link_libraries(phoo
    PRIVATE
   /home/dwight/git/build-toxcore/libtoxcore.a
   -lsodium
)
endif()
endif()

if(WIN32)
    target_link_libraries(phoo
        PRIVATE
       ${BASELIBS}
       Qt6::Widgets
       winmm.lib user32.lib kernel32.lib wsock32.lib advapi32.lib ws2_32.lib  iphlpapi.lib psapi.lib
    )
    if(DWYCO_TOXCORE)
        target_link_libraries(phoo
            PRIVATE
            optimized C:/Users/dwight/c-toxcore/_build/lib/Release/toxcore_static.lib
            debug C:/Users/dwight/c-toxcore/_build/lib/Debug/toxcore_static.lib
            optimized C:/Users/dwight/libsodium/bin/x64/Release/v143/static/libsodium.lib
            debug C:/Users/dwight/libsodium/bin/x64/Debug/v143/static/libsodium.lib
        )
    endif()
target_link_options(phoo PRIVATE binmode.obj)
endif()

if(APPLE OR IOS)
    qt_add_ios_ffmpeg_libraries(phoo)
    target_link_libraries(phoo
        PRIVATE
       ${BASELIBS}
       Qt6::Widgets
    )
    if(DWYCO_TOXCORE)
    if(IOS)
        # Built from ../c-toxcore by tox-ios.cmake.
        target_link_libraries(phoo
            PRIVATE
           toxcore_static
           libsodium::libsodium
        )
    else()
        target_link_libraries(phoo
            PRIVATE
           /opt/homebrew/lib/libtoxcore.a
           /opt/homebrew/lib/libsodium.a
        )
    endif()
    endif()
endif()

include(GNUInstallDirs)
install(TARGETS phoo
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

qt_generate_deploy_app_script(
    TARGET phoo
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)
install(SCRIPT ${deploy_script})

