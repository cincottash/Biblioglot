# Biblioglot for phones and tablets: a Qt Quick touch interface over the same core as the desktop app (books,
# layout, library, word log, translation). Android and iPads build this; desktops can build it for testing.
find_package(Qt6 6.5 REQUIRED COMPONENTS Quick QuickControls2 Svg)
# Qt's GUI internals (Qt 6.9 and later ask for them by name; earlier ones bring them with Gui).
find_package(Qt6 QUIET COMPONENTS GuiPrivate)

qt_add_executable(freereader_mobile
    main.cpp
    MobileApp.cpp
    BookPage.cpp
    StatChartItem.cpp
    CardTurnItem.cpp
    IconShape.cpp
    AndroidSystem.cpp
    AndroidSignIn.cpp
    AndroidBack.cpp
    PhoneAudiobooks.cpp
    PhoneSound.cpp
    ../app/AudiobookPlayer.cpp
    ../app/Settings.cpp
    ../app/Appearance.cpp
    ../app/ThemeCore.cpp
    ../app/ThemeData.cpp
    ../app/InterfaceLanguage.cpp
    ../app/SpeakSession.cpp
    ../app/TalkSound.cpp
    ../app/VoiceRecorder.cpp
)
set_target_properties(freereader_mobile PROPERTIES OUTPUT_NAME FreeReaderMobile)
if(ANDROID)
    # The Android app is a library loaded by Qt's Java launcher; its name is the package's library.
    set_target_properties(freereader_mobile PROPERTIES OUTPUT_NAME FreeReader)
    # Google's consent screen returns to the app through Qt's activity results (Sync's sign-in, AndroidSignIn.cpp).
    target_link_libraries(freereader_mobile PRIVATE Qt6::CorePrivate)
endif()
# Android's Back button reaches open sheets as Qt's Back key (MobileApp::handleBack, through Qt's window system input).
target_link_libraries(freereader_mobile PRIVATE Qt6::GuiPrivate)

qt_add_qml_module(freereader_mobile
    URI FreeReaderMobile
    RESOURCE_PREFIX /qt/qml
    VERSION 1.0
    QML_FILES
        qml/Main.qml
        qml/LibraryPage.qml
        qml/ReaderPage.qml
        qml/LookupSheet.qml
        qml/WordSheet.qml
        qml/SheetHead.qml
        qml/EntryView.qml
        qml/EnginePills.qml
        qml/SettingsPage.qml
        qml/Theme.qml
        qml/BarButton.qml
        qml/Icon.qml
        qml/IconButton.qml
        qml/SelectionBar.qml
        qml/DictionarySheet.qml
        qml/SheetResizer.qml
        qml/GrabBar.qml
        qml/NoteEditor.qml
        qml/Navigator.qml
        qml/SearchSheet.qml
        qml/ThemeList.qml
        qml/WordsPage.qml
        qml/WordDetailsSheet.qml
        qml/LookPanel.qml
        qml/NotebookTools.qml
        qml/StatsPage.qml
        qml/GuidePage.qml
        qml/WelcomePage.qml
        qml/TranslatePane.qml
        qml/PullRefresh.qml
        qml/HighlightButton.qml
        qml/VoiceSettings.qml
        qml/RecentlyDeletedPage.qml
        qml/PickBooksPage.qml
        qml/BookDetailsPage.qml
        qml/SpeakPage.qml
        qml/AudioBar.qml
        qml/AudioCover.qml
        qml/AudioPage.qml
        qml/AudiobookList.qml
        qml/LibrarySwitch.qml
    SOURCES
        BookPage.h
        MobileApp.h
        StatChartItem.h
        CardTurnItem.h
        IconShape.h
        PhoneAudiobooks.h
)

target_include_directories(freereader_mobile PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(freereader_mobile PRIVATE freereader_core Qt6::Quick Qt6::QuickControls2 Qt6::Svg)

# The app's controls style (the owner's report, 2026-12-16: square boxes beside rounded ones): Qt's Basic controls with
# rounded shapes; Basic for every control it doesn't name.
qt_add_library(biblioglot_style STATIC)
qt_add_qml_module(biblioglot_style
    URI BiblioglotStyle
    RESOURCE_PREFIX /qt/qml
    VERSION 1.0
    IMPORTS QtQuick.Controls.Basic
    QML_FILES
        style/Button.qml
        style/CheckBox.qml
        style/ComboBox.qml
        style/Dialog.qml
        style/DialogButtonBox.qml
        style/Menu.qml
        style/Switch.qml
        style/TextField.qml
)
target_link_libraries(biblioglot_style PRIVATE Qt6::Quick Qt6::QuickControls2)
target_link_libraries(freereader_mobile PRIVATE biblioglot_styleplugin)
# Speak: the microphone, and the recording played back (../app/VoiceRecorder.cpp; on a computer the live conversation's
# sound too: ../app/TalkSound.cpp). Sound in and out is in the module
# itself; it needs none of the media plugins left out below.
find_package(Qt6 QUIET COMPONENTS Multimedia)
if(TARGET Qt6::Multimedia)
    target_link_libraries(freereader_mobile PRIVATE Qt6::Multimedia)
    target_compile_definitions(freereader_mobile PRIVATE HAVE_MULTIMEDIA)
endif()
# Hear Pronunciation and Read Aloud: the phone's own voices (Android's text-to-speech), when this Qt has the module.
find_package(Qt6 QUIET COMPONENTS TextToSpeech)
if(TARGET Qt6::TextToSpeech)
    target_link_libraries(freereader_mobile PRIVATE Qt6::TextToSpeech)
    target_compile_definitions(freereader_mobile PRIVATE HAVE_TEXT_TO_SPEECH)
    # The voices come from Android's own text-to-speech; Qt Multimedia (a dependency of the module) is linked but
    # needs none of its media plugins, and the FFmpeg one alone would add about 10 MB of video libraries. The QML
    # debugging plugins and the test voice aren't needed in the app either. (Android only: the desktop test build
    # uses the test voice.)
    if(ANDROID)
        qt_import_plugins(freereader_mobile EXCLUDE_BY_TYPE multimedia qmltooling)
        if(TARGET Qt6::QTextToSpeechMockPlugin)
            qt_import_plugins(freereader_mobile EXCLUDE Qt6::QTextToSpeechMockPlugin)
        endif()
    endif()
endif()

# The bundled fonts and the icon (SIL Open Font License; the license texts sit next to the fonts), and the app's
# text in other languages (the desktop's files: one file for both apps).
file(GLOB MOBILE_FONT_FILES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/resources/fonts/*.ttf)
file(GLOB MOBILE_LANGUAGE_FILES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/resources/languages/*.json)
qt_add_resources(freereader_mobile mobile_resources PREFIX "/" BASE ${CMAKE_SOURCE_DIR}/resources
    FILES ${CMAKE_SOURCE_DIR}/resources/icon.svg ${MOBILE_FONT_FILES} ${MOBILE_LANGUAGE_FILES})

if(ANDROID)
    # The app's own Android files (manifest, icons), when there are any; else Qt's defaults.
    if(EXISTS ${CMAKE_SOURCE_DIR}/android/AndroidManifest.xml)
        set_target_properties(freereader_mobile PROPERTIES QT_ANDROID_PACKAGE_SOURCE_DIR ${CMAKE_SOURCE_DIR}/android)
    endif()
    # The version code Google Play needs, growing with every release: 0.7.15 -> 7015, 1.2.3 -> 1002003. A dev build
    # (0.1.0-dev) gets a low number, below any release.
    string(REGEX MATCH "^([0-9]+)\\.([0-9]+)\\.([0-9]+)" _v "${APP_VERSION}")
    if(_v)
        math(EXPR FREEREADER_VERSION_CODE "${CMAKE_MATCH_1} * 1000000 + ${CMAKE_MATCH_2} * 1000 + ${CMAKE_MATCH_3}")
    else()
        set(FREEREADER_VERSION_CODE 1)
    endif()
    # Android 16 (API 36): what Google Play requires of new apps and updates since 2026-08-31.
    set_target_properties(freereader_mobile PROPERTIES
        QT_ANDROID_PACKAGE_NAME org.cincottash.freereader
        QT_ANDROID_TARGET_SDK_VERSION 36
        QT_ANDROID_MIN_SDK_VERSION 28
        QT_ANDROID_VERSION_NAME ${APP_VERSION}
        QT_ANDROID_VERSION_CODE ${FREEREADER_VERSION_CODE})
    # HTTPS (Gemini, the dictionary downloads): Qt for Android uses OpenSSL, which isn't part of Android.
    if(DEFINED FREEREADER_ANDROID_OPENSSL_DIR)
        set_property(TARGET freereader_mobile APPEND PROPERTY QT_ANDROID_EXTRA_LIBS
            ${FREEREADER_ANDROID_OPENSSL_DIR}/${CMAKE_ANDROID_ARCH_ABI}/libcrypto_3.so
            ${FREEREADER_ANDROID_OPENSSL_DIR}/${CMAKE_ANDROID_ARCH_ABI}/libssl_3.so)
    endif()
    # Sentences translated without the internet: Bergamot as a library, built before the app (src/translator). A build
    # without it has everything else.
    if(DEFINED FREEREADER_ANDROID_TRANSLATOR_DIR)
        set_property(TARGET freereader_mobile APPEND PROPERTY QT_ANDROID_EXTRA_LIBS
            ${FREEREADER_ANDROID_TRANSLATOR_DIR}/${CMAKE_ANDROID_ARCH_ABI}/libbiblioglot_translator.so)
        target_compile_definitions(freereader_mobile PRIVATE HAVE_TRANSLATOR_LIBRARY)
    endif()
endif()

if(IOS)
    # What Java does on Android, in Objective-C++.
    enable_language(OBJCXX)
    set(APPLE_SOURCES AppleSystem.mm AppleSound.mm ../app/TalkSoundApple.mm)
    target_sources(freereader_mobile PRIVATE ${APPLE_SOURCES})
    set_source_files_properties(${APPLE_SOURCES} PROPERTIES COMPILE_OPTIONS -fobjc-arc)
    foreach(framework UIKit SafariServices AVFoundation MediaPlayer UniformTypeIdentifiers)
        target_link_libraries(freereader_mobile PRIVATE "-framework ${framework}")
    endforeach()
    # The version as Apple wants it: numbers only.
    string(REGEX MATCH "^[0-9]+\\.[0-9]+\\.[0-9]+" APPLE_VERSION "${APP_VERSION}")
    configure_file(${CMAKE_SOURCE_DIR}/ios/Info.plist.in ${CMAKE_CURRENT_BINARY_DIR}/Info.plist @ONLY)
    set(APPLE_ASSETS ${CMAKE_SOURCE_DIR}/ios/Assets.xcassets)
    target_sources(freereader_mobile PRIVATE ${APPLE_ASSETS})
    set_source_files_properties(${APPLE_ASSETS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(freereader_mobile PROPERTIES
        OUTPUT_NAME Biblioglot
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_BINARY_DIR}/Info.plist
        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER org.cincottash.biblioglot
        XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"   # iPhone and iPad
        XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME AppIcon)
    # Without FFmpeg, which would have to be added: Apple's own player does the sound.
    foreach(plugin QTextToSpeechMockPlugin QFFmpegMediaPlugin)
        if(TARGET Qt6::${plugin})
            qt_import_plugins(freereader_mobile EXCLUDE Qt6::${plugin})
        endif()
    endforeach()
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(freereader_mobile PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
