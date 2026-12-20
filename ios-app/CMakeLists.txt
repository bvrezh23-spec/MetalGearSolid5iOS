cmake_minimum_required(VERSION 3.25)

project(mgs5_ios LANGUAGES CXX OBJCXX)
add_subdirectory(../ios-cpu ios-cpu)

set(REXGLUE_IOS_SOURCE "" CACHE PATH "Patched ReXGlue 0.13.1 source tree")
set(REXGLUE_IOS_LIB_DIR "${REXGLUE_IOS_SOURCE}/out/ios-arm64"
    CACHE PATH "Directory containing the Release iOS runtime libraries")
set(MGS5_BUNDLE_IDENTIFIER "org.mgs5recomp.ios"
    CACHE STRING "Bundle identifier for the local Metal Gear Solid V build")

set(MGS5_APP_ICON_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/../local/AppIcon.xcassets"
    CACHE PATH "Optional local asset catalog containing AppIcon")
if (IS_DIRECTORY "${MGS5_APP_ICON_ASSETS}/AppIcon.appiconset")
  set(mgs5_icon_info [=[
    <key>CFBundleIcons</key>
    <dict>
        <key>CFBundlePrimaryIcon</key>
        <dict>
            <key>CFBundleIconName</key>
            <string>AppIcon</string>
            <key>CFBundleIconFiles</key>
            <array><string>AppIcon60x60</string></array>
        </dict>
    </dict>
    <key>CFBundleIcons~ipad</key>
    <dict>
        <key>CFBundlePrimaryIcon</key>
        <dict>
            <key>CFBundleIconName</key>
            <string>AppIcon</string>
            <key>CFBundleIconFiles</key>
            <array><string>AppIcon60x60</string><string>AppIcon76x76</string></array>
        </dict>
    </dict>
]=])
endif()

if (NOT EXISTS "${REXGLUE_IOS_SOURCE}/thirdparty/sdl3/include/SDL3/SDL_main.h")
  message(FATAL_ERROR "Set REXGLUE_IOS_SOURCE to the patched ReXGlue checkout with submodules")
endif ()

add_executable(mgs5 MACOSX_BUNDLE main.mm game_overlay.mm game_settings.mm guest_hooks.mm
  shader_store_sharing.mm ../game_fixes.cpp)
set_target_properties(mgs5 PROPERTIES
  CXX_STANDARD 23 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
  MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
  MACOSX_BUNDLE_GUI_IDENTIFIER "${MGS5_BUNDLE_IDENTIFIER}"
  OBJCXX_STANDARD 23 OBJCXX_STANDARD_REQUIRED ON OBJCXX_EXTENSIONS OFF
  XCODE_ATTRIBUTE_CODE_SIGN_ENTITLEMENTS "${CMAKE_CURRENT_SOURCE_DIR}/App.entitlements"
  BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "@executable_path/Frameworks")
target_include_directories(mgs5 PRIVATE
  "${REXGLUE_IOS_SOURCE}/include" "${REXGLUE_SDK}/include" "${MGS5_GENERATED_DIR}"
  "${CMAKE_CURRENT_SOURCE_DIR}/.."
  "${REXGLUE_IOS_SOURCE}/thirdparty/sdl3/include")
target_compile_definitions(mgs5 PRIVATE REX_PHYSICAL_OFFSET_IN_CODE=1)
target_compile_options(mgs5 PRIVATE -fexperimental-library -fno-char8_t -fobjc-arc)
target_link_libraries(mgs5 PRIVATE mgs5_ios_cpu
  "-framework Foundation" "-framework UIKit" "-framework CoreGraphics"
  "-framework UniformTypeIdentifiers")

set(linked_libraries rexbase rexppc rexapp rexkernel rexxam rexxbdm SDL3.0 rexgpu-xenos-vulkan)
set(runtime_modules rexfilesystem rexhid rexapu rexui rexgpu rexapu-sdl3
    rexhid-sdl3 rexui-sdl3)
set(bundled_libraries)
foreach (name IN LISTS linked_libraries runtime_modules)
  set(library "${REXGLUE_IOS_LIB_DIR}/lib${name}.dylib")
  if (NOT EXISTS "${library}")
    message(FATAL_ERROR "Missing iOS runtime library ${library}")
  endif ()
  list(APPEND bundled_libraries "${library}")
  if (name IN_LIST linked_libraries)
    target_link_libraries(mgs5 PRIVATE "${library}")
  endif ()
endforeach ()

add_library(mgs5_remoteio SHARED remoteio.mm)
set_target_properties(mgs5_remoteio PROPERTIES
  OUTPUT_NAME rexapu-remoteio
  BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "@loader_path"
  OBJCXX_STANDARD 23 OBJCXX_STANDARD_REQUIRED ON OBJCXX_EXTENSIONS OFF)
target_include_directories(mgs5_remoteio PRIVATE "${REXGLUE_SDK}/include")
target_compile_options(mgs5_remoteio PRIVATE -fexperimental-library -fno-char8_t -fobjc-arc)
target_link_libraries(mgs5_remoteio PRIVATE
  "${REXGLUE_IOS_LIB_DIR}/librexbase.dylib" objc
  "-framework Foundation" "-framework AVFoundation" "-framework AudioToolbox")
add_dependencies(mgs5 mgs5_remoteio)

set(MGS5_METAL_DRIVER "" CACHE FILEPATH "librexgpu-xenos-metal.dylib built by metal-driver/build-ios.sh")
if (MGS5_METAL_DRIVER)
  if (NOT EXISTS "${MGS5_METAL_DRIVER}")
    message(FATAL_ERROR "Missing Metal driver ${MGS5_METAL_DRIVER}")
  endif ()
  list(APPEND bundled_libraries "${MGS5_METAL_DRIVER}")
endif ()
list(APPEND bundled_libraries "$<TARGET_FILE:mgs5_remoteio>")

set_property(TARGET mgs5 APPEND PROPERTY LINK_DEPENDS "${bundled_libraries}")
add_custom_command(TARGET mgs5 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_DIR:mgs5>/Frameworks"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${bundled_libraries}
          "$<TARGET_BUNDLE_DIR:mgs5>/Frameworks"
  VERBATIM)

# The shader store recorded while playing (local/shader-store, made with
# tools/merge_shader_store.py), shipped in the app and installed at launch by shader_store_seed.h.
# It holds game microcode, so it stays in the private local folder.
set(MGS5_SHADER_STORE "${CMAKE_CURRENT_SOURCE_DIR}/../local/shader-store"
    CACHE PATH "Optional folder of recorded shader store files to ship in the app")
file(GLOB store_files CONFIGURE_DEPENDS "${MGS5_SHADER_STORE}/*.xsh" "${MGS5_SHADER_STORE}/*.xpso")
if (store_files)
  set_property(TARGET mgs5 APPEND PROPERTY LINK_DEPENDS "${store_files}")
  add_custom_command(TARGET mgs5 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_DIR:mgs5>/shader-store"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${store_files}
            "$<TARGET_BUNDLE_DIR:mgs5>/shader-store"
    VERBATIM)
endif ()

if (mgs5_icon_info)
  file(GLOB_RECURSE icon_files CONFIGURE_DEPENDS "${MGS5_APP_ICON_ASSETS}/*")
  set_property(TARGET mgs5 APPEND PROPERTY LINK_DEPENDS "${icon_files}")
  add_custom_command(TARGET mgs5 POST_BUILD
    COMMAND xcrun actool --compile "$<TARGET_BUNDLE_DIR:mgs5>"
            --platform iphoneos --minimum-deployment-target "${CMAKE_OSX_DEPLOYMENT_TARGET}"
            --target-device iphone --target-device ipad --app-icon AppIcon
            --output-partial-info-plist "${CMAKE_CURRENT_BINARY_DIR}/AppIcon-info.plist"
            "${MGS5_APP_ICON_ASSETS}"
    VERBATIM)
endif()
