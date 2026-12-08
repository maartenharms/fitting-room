cmake_minimum_required(VERSION 3.21)

project(FittingRoom VERSION 2.0.0 LANGUAGES CXX)

option(FR_BODY_STUDIO "Compile the Body Studio authoring workbench into the plugin" ON)
option(FR_BODY_STUDIO_DEV "Build the isolated Body Studio development channel" OFF)

option(FR_DIAG "Diagnostic build: two log sinks, the face census, the appearance watch forced on" OFF)
if(FR_DIAG)
    message(STATUS "FittingRoom: DIAGNOSTIC build. Do not release this.")
endif()
set(FR_BUILD_ID "release" CACHE STRING "Build/channel identifier embedded in development artifacts")
if(FR_BODY_STUDIO_DEV)
    if(FR_BUILD_ID STREQUAL "" OR FR_BUILD_ID STREQUAL "release")
        message(FATAL_ERROR "FR_BODY_STUDIO_DEV requires a non-release FR_BUILD_ID")
    endif()
    set(FR_BODY_STUDIO ON CACHE BOOL "Compile the Body Studio authoring workbench into the plugin" FORCE)
    set(FR_DATA_SUBDIR "FittingRoom.BodyStudioDev/${FR_BUILD_ID}")
else()
    set(FR_DATA_SUBDIR "Fitting Room")
endif()

set(ENABLE_SKYRIM_VR OFF CACHE BOOL "Fitting Room supports SE and AE only" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "CommonLibSSE-NG tests are not built by this consumer" FORCE)
add_subdirectory(extern/CommonLibSSE-NG EXCLUDE_FROM_ALL)
target_compile_options(CommonLibSSE PRIVATE /wd4062)
include("${CMAKE_CURRENT_SOURCE_DIR}/extern/CommonLibSSE-NG/cmake/CommonLibSSE.cmake")
get_directory_property(FR_COMMONLIB_VERSION DIRECTORY extern/CommonLibSSE-NG DEFINITION CommonLibSSE_VERSION)
message(STATUS "FittingRoom builds on CommonLibSSE-NG ${FR_COMMONLIB_VERSION}")
# jsoncpp's exported config predates CMake 3.5's policy floor.
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
find_package(jsoncpp CONFIG REQUIRED)
unset(CMAKE_POLICY_VERSION_MINIMUM)
find_package(imgui CONFIG REQUIRED)
find_package(tinyxml2 CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(directxtex CONFIG REQUIRED)
find_package(safetyhook CONFIG REQUIRED)

configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.rc.in"
               "${CMAKE_CURRENT_BINARY_DIR}/version.rc" @ONLY)

add_commonlibsse_plugin(${PROJECT_NAME}
    SOURCES
        "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
        src/PCH.h
        src/BuildChannel.h
        src/plugin.cpp
        src/VersionCheck.h
        src/VersionCheck.cpp
        src/MenuHandlerVtable.h
        src/MenuHandlerVtable.cpp
        src/GpuAccess.h
        src/RendererData.h
        src/HitEffects.h
        src/VmCall.h
        src/VmCall.cpp
        src/REAugments.h
        src/REAugments.cpp
        src/StyleRef.h
        src/StyleRef.cpp
        src/StyleCatalog.h
        src/StyleCatalog.cpp
        src/SetDetector.h
        src/SetDetector.cpp
        src/AutoPresets.h
        src/AutoPresets.cpp
        src/EditorGate.h
        src/FooterNotice.h
        src/OutfitTabs.h
        src/ShowcaseTabs.h
        src/ApparelPreviewSignal.h
        src/SamCompat.h
        src/SamCompat.cpp
        src/MenuStudioCompat.h
        src/MenuStudioCompat.cpp
        src/CrashGuard.h
        src/CrashGuard.cpp
        src/Favorites.h
        src/Favorites.cpp
        src/LegacyFiles.h
        src/LegacyFiles.cpp
        src/RecentMods.h
        src/RecentMods.cpp
        src/GameIcons.h
        src/GameIcons.cpp
        src/Diagnostics.h
        src/Diagnostics.cpp
        src/CbpcArmorClass.h
        src/CbpcArmorClass.cpp
        src/CbpcRefresh.h
        src/CbpcRefresh.cpp
        src/FsmpXmlOverrides.h
        src/FsmpXmlOverrides.cpp
        src/PreviewFrame.h
        src/PreviewGrid.h
        src/PresetScene.h
        src/PreviewScopes.h
        src/PreviewScopes.cpp
        src/PreviewManifest.h
        src/NifModelLoader.h
        src/NifModelLoader.cpp
        src/MeshExtractor.h
        src/MeshExtractor.cpp
        src/PreviewRenderer.h
        src/PreviewRenderer.cpp
        src/PreviewPng.h
        src/PreviewPng.cpp
        src/PreviewDiskCache.h
        src/PreviewDiskCache.cpp
        src/PreviewCache.h
        src/PreviewCache.cpp
        src/Mannequin.h
        src/Mannequin.cpp
        src/NpcHair.h
        src/NpcHair.cpp
        src/NpcHairSettle.h
        src/NpcHairSettle.cpp
        src/FsmpBridge.h
        src/FsmpBridge.cpp
        src/SculptCheck.h
        src/SculptWitness.h
        src/SculptWitness.cpp
        src/MenuStudioApi.h
        src/MenuStudioApi.cpp
        src/CameraFrame.h
        src/CameraFrame.cpp
        src/HostGuard.h
        src/HostGuard.cpp
        src/SceneGuard.h
        src/SceneGuard.cpp
        src/RaceSwitchSink.h
        src/RaceSwitchSink.cpp
        src/NpcLoadSink.h
        src/NpcLoadSink.cpp
        src/HeadEditorSink.h
        src/HeadEditorSink.cpp
        src/OutfitSession.h
        src/OutfitSession.cpp
        src/BipedHooks.h
        src/BipedHooks.cpp
        src/RealWorn.h
        src/BipedPost.h
        src/BipedPost.cpp
        src/WeaponSlots.h
        src/WeaponHooks.h
        src/WeaponHooks.cpp
        src/WeaponPreview.h
        src/WeaponPreview.cpp
        src/Hotkeys.h
        src/Hotkeys.cpp
        src/TextEntry.h
        src/TextEntry.cpp
        src/MenuButton.h
        src/MenuButton.cpp
        src/LoreModule.h
        src/LoreModule.cpp
        src/DirectEntry.h
        src/DirectEntry.cpp
        extern/RaceMenu/IPluginInterface.h
        src/RaceMenuMorphApi.h
        src/RaceMenuMorphApi.cpp
        src/ShapeOverlay.h
        src/NodeTransformApi.h
        src/NodeTransformApi.cpp
        src/BodyMorphCatalogParse.h
        src/BodyMorphCatalog.h
        src/BodyMorphCatalog.cpp
        src/BodyMorphPresets.h
        src/BodyMorphPresets.cpp
        src/ShapeUI.h
        src/ShapeUI.cpp
        src/OverlayPlan.h
        src/OverlayApi.h
        src/OverlayApi.cpp
        src/OverlayLocations.h
        src/OverlayLocations.cpp
        src/PaintScrape.h
        src/PaintScrape.cpp
        src/OverlayTextures.h
        src/OverlayTextures.cpp
        src/OverlayThumbs.h
        src/OverlayThumbs.cpp
        src/OverlaysUI.h
        src/OverlaysUI.cpp
        src/OverlayTransform.h
        src/OverlayReconcile.h
        src/CharacterSex.cpp
        src/FaceSliderHold.h
        src/FaceSliderHold.cpp
        src/LookFaceTint.h
        src/LookFaceTint.cpp
        src/MakeupBaseline.h
        src/MakeupBaseline.cpp
        src/OverlayBaseline.cpp
        src/OverlayReconcile.cpp
        src/Overlay1P.h
        src/Overlay1P.cpp
        src/OverlayBake.h
        src/OverlayBake.cpp
        src/TextureLoad.h
        src/TextureLoad.cpp
        src/PresetRequirements.h
        src/SkinImport.h
        src/SkinPlan.h
        src/SkinPacks.h
        src/SkinPacks.cpp
        src/SkinRivals.h
        src/SkinRivals.cpp
        src/SkinApi.h
        src/SkinApi.cpp
        src/MakeupPlan.h
        src/MakeupApi.h
        src/MakeupApi.cpp
        src/RaceTint.h
        src/RaceTint.cpp
        src/ObodyApi.h
        src/ObodyApi.cpp
        extern/OBody_API.h
        src/DefaultLook.h
        src/DefaultLook.cpp
        src/HairColor.h
        src/HairColor.cpp
        src/HeadBuildHook.h
        src/HeadBuildHook.cpp
        src/MaterialReading.h
        src/MaterialReading.cpp
        src/HairStyle.h
        src/HeadPartPlan.h
        src/HeadPart.h
        src/HeadPart.cpp
        src/DyeGate.h
        src/DyeQuality.h
        src/OutfitDye.h
        src/OutfitDye.cpp
        src/Requip.cpp
        src/DyeTexture.h
        src/DyeTexture.cpp
        src/EditorUI.h
        src/EditorUI.cpp
        src/FuckCompat.h
        src/TutorialPlan.h
        src/Tutorial.h
        src/Tutorial.cpp
        src/EditorWindow.h
        src/EditorWindow.cpp
        src/Inventory3DHooks.h
        src/Inventory3DHooks.cpp
        src/EditorStyle.h
        src/EditorStyle.cpp
        src/JsonCodec.h
        src/JsonCodec.cpp
        src/ProfileCodec.h
        src/ProfileCodec.cpp
        src/ProfilePlan.h
        src/ProfileStore.h
        src/ProfileStore.cpp
        src/ProfileCapture.h
        src/ProfileCapture.cpp
        src/ProfileApply.h
        src/ProfileApply.cpp
        src/ProfilesUI.h
        src/ProfilesUI.cpp
        src/PresetBrowse.h
        src/PresetBrowse.cpp
        src/Portrait.h
        src/Portrait.cpp
        src/PortraitPlan.h
        src/PresetStore.h
        src/PresetStore.cpp
        src/DyeSchemes.h
        src/DyeSchemes.cpp
        src/DyePalette.h
        src/DyePalette.cpp
        src/MyDyes.h
        src/MyDyes.cpp
        src/DyeGrid.h
        src/DyeGrid.cpp
        src/DyeHistory.h
        src/DyeHistory.cpp
        src/DyeConditions.h
        src/DyeConditions.cpp
        src/DyeRequirements.h
        src/DyeRequirements.cpp
        src/DyeRules.h
        src/DyeRules.cpp
        src/DyeUnlocks.h
        src/DyeUnlocks.cpp
        src/SharedCollection.h
        src/SharedCollection.cpp
        src/SharedDyeUnlocks.h
        src/SharedDyeUnlocks.cpp
        src/SeamstoneCharge.h
        src/SoulGems.h
        src/SoulGems.cpp
        src/HookSite.h
        src/SkeeHookCensus.h
        src/ItemCardCharge.h
        src/ItemCardCharge.cpp
        src/SeamstoneRecharge.h
        src/SeamstoneRecharge.cpp
        src/BodyMeshPath.h
        src/BodyMeshPath.cpp
        src/DyeWorld.h
        src/DyeWorld.cpp
        src/DyeStatDeed.h
        src/DyeStats.h
        src/DyeStats.cpp
        src/DyePromotion.h
        src/DyePromotion.cpp
        src/DyeCardQueue.h
        src/DyeCardQueue.cpp
        src/DyeUnlockCard.h
        src/DyeUnlockCard.cpp
        src/DyeTick.h
        src/DyeTick.cpp
        src/Persistence.h
        src/Persistence.cpp
        src/Collection.h
        src/Collection.cpp
        src/CostMode.h
        src/Settings.h
        src/Settings.cpp
        src/SettingsUI.h
        src/SettingsUI.cpp
        src/RuleModel.h
        src/RuleEngine.h
        src/RuleEngine.cpp
        src/RuleCodec.h
        src/RuleCodec.cpp
        src/AdvancedConditionParse.h
        src/AdvancedCondition.h
        src/AdvancedCondition.cpp
        src/RuleStore.h
        src/RuleStore.cpp
        src/WorldWatch.h
        src/WorldWatch.cpp
        src/RulesUI.h
        src/RulesUI.cpp
)

if(FR_BODY_STUDIO)
    target_sources(${PROJECT_NAME} PRIVATE
        src/BodyStudioProofData.h
        src/BodyStudioProofData.cpp
        src/BodyPreset.h
        src/BodyMorphPlan.h
        src/BodySlideCatalog.h
        src/BodySlideCatalog.cpp
        src/BodyMorphData.cpp
        src/BodyMorphSource.cpp
        src/BodyCardScene.h
        src/BodyCardScene.cpp
        src/BodyPresetJson.h
        src/BodyPresetJson.cpp
        src/BodyPresetStore.h
        src/BodyPresetStore.cpp
        src/BodyStudioUI.h
        src/BodyStudioUI.cpp
        src/BodyStudioDraft.h
        src/BodyStudioLayout.h
        src/BodyStudioProof.h
        src/BodyStudioProof.cpp
        src/BodyWeight.h
        src/BodyWeight.cpp
        src/DefaultBody.h
        src/DefaultBody.cpp)
endif()

target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)
target_precompile_headers(${PROJECT_NAME} PRIVATE src/PCH.h)
target_link_libraries(${PROJECT_NAME} PRIVATE JsonCpp::JsonCpp imgui::imgui
                                              safetyhook::safetyhook
                                              Microsoft::DirectXTex
                                              d3d11 dxgi d3dcompiler windowscodecs)
if(FR_BODY_STUDIO)
    target_link_libraries(${PROJECT_NAME} PRIVATE tinyxml2::tinyxml2)
endif()
target_compile_definitions(${PROJECT_NAME} PRIVATE IMGUI_DEFINE_MATH_OPERATORS)
target_compile_definitions(${PROJECT_NAME} PRIVATE
    FR_BUILD_ID="${FR_BUILD_ID}"
    FR_COMMONLIB_VERSION="${FR_COMMONLIB_VERSION}"
    FR_DATA_SUBDIR="${FR_DATA_SUBDIR}"
    $<$<BOOL:${FR_BODY_STUDIO}>:FR_BODY_STUDIO=1>
    $<$<BOOL:${FR_BODY_STUDIO_DEV}>:FR_BODY_STUDIO_DEV=1>
    $<$<BOOL:${FR_DIAG}>:FR_DIAG=1>)

# A PDB ships beside the DLL so crash logs name functions. /DEBUG turns /OPT:REF and /OPT:ICF off, so they're asked for
if (MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE $<$<NOT:$<CONFIG:Debug>>:/Zi>)
    target_link_options(${PROJECT_NAME} PRIVATE
        $<$<NOT:$<CONFIG:Debug>>:/DEBUG /OPT:REF /OPT:ICF>)
endif ()

# Unit tests for the save formats and the maths, off unless asked for
option(FR_TESTS "Build the standalone unit tests" OFF)
if(FR_TESTS)
add_executable(BodyMorphPlanTests tests/test_body_morph_plan.cpp)
target_compile_features(BodyMorphPlanTests PRIVATE cxx_std_23)
target_include_directories(BodyMorphPlanTests PRIVATE src)

add_executable(BodyFitTests tests/test_body_fit.cpp)
target_compile_features(BodyFitTests PRIVATE cxx_std_23)
target_include_directories(BodyFitTests PRIVATE src)

add_executable(SkinBindPoseTests tests/test_skin_bind_pose.cpp)
target_compile_features(SkinBindPoseTests PRIVATE cxx_std_23)
target_include_directories(SkinBindPoseTests PRIVATE src)

add_executable(BodyMeshPathTests tests/test_body_mesh_path.cpp)
target_compile_features(BodyMeshPathTests PRIVATE cxx_std_23)
target_include_directories(BodyMeshPathTests PRIVATE src)

add_executable(BodySlideCatalogTests
    tests/test_body_slide_catalog.cpp
    src/BodySlideCatalog.cpp)
target_compile_features(BodySlideCatalogTests PRIVATE cxx_std_23)
target_include_directories(BodySlideCatalogTests PRIVATE src)
target_link_libraries(BodySlideCatalogTests PRIVATE tinyxml2::tinyxml2 spdlog::spdlog)

add_executable(BodyPresetStoreTests
    tests/test_body_preset_store.cpp
    src/BodyPresetJson.cpp
    src/BodyPresetStore.cpp)
target_compile_features(BodyPresetStoreTests PRIVATE cxx_std_23)
target_include_directories(BodyPresetStoreTests PRIVATE src)
target_compile_definitions(BodyPresetStoreTests PRIVATE
    FR_BODY_STUDIO_DEV=1
    FR_BUILD_ID="test-build"
    FR_DATA_SUBDIR="FittingRoom.BodyStudioDev/test-build")
target_link_libraries(BodyPresetStoreTests PRIVATE JsonCpp::JsonCpp tinyxml2::tinyxml2)

add_executable(OutfitTests tests/test_outfit.cpp)
target_compile_features(OutfitTests PRIVATE cxx_std_23)
target_include_directories(OutfitTests PRIVATE src)

add_executable(PersistenceTests tests/test_persistence.cpp)
target_compile_features(PersistenceTests PRIVATE cxx_std_23)
target_include_directories(PersistenceTests PRIVATE src)

add_executable(JsonCodecTests
    tests/test_jsoncodec.cpp
    src/JsonCodec.cpp)
target_compile_features(JsonCodecTests PRIVATE cxx_std_23)
target_include_directories(JsonCodecTests PRIVATE src)
target_link_libraries(JsonCodecTests PRIVATE JsonCpp::JsonCpp)

add_executable(ProfileCodecTests
    tests/test_profilecodec.cpp
    src/ProfileCodec.cpp
    src/JsonCodec.cpp
    src/BodyPresetJson.cpp)
target_compile_features(ProfileCodecTests PRIVATE cxx_std_23)
target_include_directories(ProfileCodecTests PRIVATE src)
target_link_libraries(ProfileCodecTests PRIVATE JsonCpp::JsonCpp)

add_executable(ProfilePlanTests
    tests/test_profileplan.cpp
    src/ProfileCodec.cpp
    src/JsonCodec.cpp
    src/BodyPresetJson.cpp)
target_compile_features(ProfilePlanTests PRIVATE cxx_std_23)
target_include_directories(ProfilePlanTests PRIVATE src)
target_link_libraries(ProfilePlanTests PRIVATE JsonCpp::JsonCpp)

add_executable(ProfileStoreTests
    tests/test_profile_store.cpp
    src/ProfileStore.cpp
    src/ProfileCodec.cpp
    src/JsonCodec.cpp
    src/BodyPresetJson.cpp)
target_compile_features(ProfileStoreTests PRIVATE cxx_std_23)
target_include_directories(ProfileStoreTests PRIVATE src)
target_compile_definitions(ProfileStoreTests PRIVATE
    FR_BODY_STUDIO_DEV=1
    FR_BUILD_ID="test-build"
    FR_DATA_SUBDIR="FittingRoom.BodyStudioDev/test-build")
target_link_libraries(ProfileStoreTests PRIVATE JsonCpp::JsonCpp)

add_executable(DyeSchemesTests
    tests/test_dyeschemes.cpp
    src/DyeSchemes.cpp
    src/JsonCodec.cpp)
target_compile_features(DyeSchemesTests PRIVATE cxx_std_23)
target_include_directories(DyeSchemesTests PRIVATE src)
target_link_libraries(DyeSchemesTests PRIVATE JsonCpp::JsonCpp)

add_executable(DyePaletteTests
    tests/test_dyepalette.cpp
    src/DyePalette.cpp
    src/JsonCodec.cpp)
target_compile_features(DyePaletteTests PRIVATE cxx_std_23)
target_include_directories(DyePaletteTests PRIVATE src)
target_link_libraries(DyePaletteTests PRIVATE JsonCpp::JsonCpp)

add_executable(MyDyesTests
    tests/test_mydyes.cpp
    src/MyDyes.cpp
    src/DyePalette.cpp
    src/JsonCodec.cpp)
target_compile_features(MyDyesTests PRIVATE cxx_std_23)
target_include_directories(MyDyesTests PRIVATE src)
target_link_libraries(MyDyesTests PRIVATE JsonCpp::JsonCpp)

add_executable(DyeConditionsTests
    tests/test_dyeconditions.cpp
    src/DyeConditions.cpp)
target_compile_features(DyeConditionsTests PRIVATE cxx_std_23)
target_include_directories(DyeConditionsTests PRIVATE src)
target_link_libraries(DyeConditionsTests PRIVATE JsonCpp::JsonCpp)

add_executable(DyeStatDeedTests tests/test_dyestatdeed.cpp)
target_compile_features(DyeStatDeedTests PRIVATE cxx_std_23)
target_include_directories(DyeStatDeedTests PRIVATE src)

add_executable(DyeUnlocksTests
    tests/test_dyeunlocks.cpp
    src/DyeUnlocks.cpp)
target_compile_features(DyeUnlocksTests PRIVATE cxx_std_23)
target_include_directories(DyeUnlocksTests PRIVATE src)

add_executable(LegacyFilesTests
    tests/test_legacyfiles.cpp
    src/LegacyFiles.cpp)
target_compile_features(LegacyFilesTests PRIVATE cxx_std_23)
target_include_directories(LegacyFilesTests PRIVATE src)

add_executable(SharedDyeUnlocksTests
    tests/test_shareddyeunlocks.cpp
    src/SharedDyeUnlocks.cpp
    src/DyeUnlocks.cpp)
target_compile_features(SharedDyeUnlocksTests PRIVATE cxx_std_23)
target_include_directories(SharedDyeUnlocksTests PRIVATE src)
target_link_libraries(SharedDyeUnlocksTests PRIVATE JsonCpp::JsonCpp)

add_executable(DyeHistoryTests
    tests/test_dyehistory.cpp
    src/DyeHistory.cpp
    src/DyePalette.cpp
    src/JsonCodec.cpp)
target_compile_features(DyeHistoryTests PRIVATE cxx_std_23)
target_include_directories(DyeHistoryTests PRIVATE src)
target_link_libraries(DyeHistoryTests PRIVATE JsonCpp::JsonCpp)

add_executable(DyeRulesTests
    tests/test_dyerules.cpp
    src/DyeRules.cpp
    src/DyeConditions.cpp)
target_compile_features(DyeRulesTests PRIVATE cxx_std_23)
target_include_directories(DyeRulesTests PRIVATE src)
target_link_libraries(DyeRulesTests PRIVATE JsonCpp::JsonCpp)

add_executable(DyeRequirementsTests
    tests/test_dyerequirements.cpp
    src/DyeRequirements.cpp
    src/DyeConditions.cpp)
target_compile_features(DyeRequirementsTests PRIVATE cxx_std_23)
target_include_directories(DyeRequirementsTests PRIVATE src)
target_link_libraries(DyeRequirementsTests PRIVATE JsonCpp::JsonCpp)

add_executable(DyePromotionTests
    tests/test_dyepromotion.cpp
    src/DyePromotion.cpp
    src/DyeRules.cpp
    src/DyeConditions.cpp
    src/DyeUnlocks.cpp
    src/DyePalette.cpp
    src/JsonCodec.cpp)
target_compile_features(DyePromotionTests PRIVATE cxx_std_23)
target_include_directories(DyePromotionTests PRIVATE src)
target_link_libraries(DyePromotionTests PRIVATE JsonCpp::JsonCpp)
target_compile_definitions(DyePromotionTests PRIVATE
    FR_DIST_DIR="${CMAKE_SOURCE_DIR}/dist/FUCKs/Fitting Room")

add_executable(SetDetectorTests
    tests/test_setdetector.cpp
    src/SetDetector.cpp)
target_compile_features(SetDetectorTests PRIVATE cxx_std_23)
target_include_directories(SetDetectorTests PRIVATE src)

add_executable(ShapeOverlayTests tests/test_shapeoverlay.cpp)
target_compile_features(ShapeOverlayTests PRIVATE cxx_std_23)
target_include_directories(ShapeOverlayTests PRIVATE src)

add_executable(OverlayPlanTests tests/test_overlayplan.cpp)
target_compile_features(OverlayPlanTests PRIVATE cxx_std_23)
target_include_directories(OverlayPlanTests PRIVATE src)

add_executable(SkinPlanTests tests/test_skinplan.cpp)
target_compile_features(SkinPlanTests PRIVATE cxx_std_23)
target_include_directories(SkinPlanTests PRIVATE src)

add_executable(OverlayTransformTests tests/test_overlaytransform.cpp)
target_compile_features(OverlayTransformTests PRIVATE cxx_std_23)
target_include_directories(OverlayTransformTests PRIVATE src)

add_executable(OverlayLocationsTests
    tests/test_overlaylocations.cpp
    src/OverlayLocations.cpp)
target_compile_features(OverlayLocationsTests PRIVATE cxx_std_23)
target_include_directories(OverlayLocationsTests PRIVATE src)
target_link_libraries(OverlayLocationsTests PRIVATE JsonCpp::JsonCpp)
target_compile_definitions(OverlayLocationsTests PRIVATE
    FR_DIST_DIR="${CMAKE_SOURCE_DIR}/dist/FUCKs/Fitting Room")

add_executable(MakeupPlanTests tests/test_makeupplan.cpp)
target_compile_features(MakeupPlanTests PRIVATE cxx_std_23)
target_include_directories(MakeupPlanTests PRIVATE src)

add_executable(BodyMorphCatalogTests tests/test_bodymorphcatalog.cpp)
target_compile_features(BodyMorphCatalogTests PRIVATE cxx_std_23)
target_include_directories(BodyMorphCatalogTests PRIVATE src)

add_executable(BodyMorphTriTests tests/test_bodymorphtri.cpp)
target_compile_features(BodyMorphTriTests PRIVATE cxx_std_23)
target_include_directories(BodyMorphTriTests PRIVATE src)

add_executable(WeaponSlotsTests tests/test_weaponslots.cpp)
target_compile_features(WeaponSlotsTests PRIVATE cxx_std_23)
target_include_directories(WeaponSlotsTests PRIVATE src)

add_executable(SculptCheckTests tests/test_sculptcheck.cpp)
target_compile_features(SculptCheckTests PRIVATE cxx_std_23)
target_include_directories(SculptCheckTests PRIVATE src)

add_executable(ApparelPreviewWireTests tests/test_apparelpreviewwire.cpp)
target_compile_features(ApparelPreviewWireTests PRIVATE cxx_std_23)
target_include_directories(ApparelPreviewWireTests PRIVATE src)

add_executable(DyeQualityTests tests/test_dyequality.cpp)
target_compile_features(DyeQualityTests PRIVATE cxx_std_23)
target_include_directories(DyeQualityTests PRIVATE src)

add_executable(DyeRampTests tests/test_dyeramp.cpp)
target_compile_features(DyeRampTests PRIVATE cxx_std_23)
target_include_directories(DyeRampTests PRIVATE src)

add_executable(DyeBlendTests tests/test_dyeblend.cpp)
target_compile_features(DyeBlendTests PRIVATE cxx_std_23)
target_include_directories(DyeBlendTests PRIVATE src)

add_executable(DyeKeyTests tests/test_dyekey.cpp)
target_compile_features(DyeKeyTests PRIVATE cxx_std_23)
target_include_directories(DyeKeyTests PRIVATE src)

add_executable(DyeStrengthTests tests/test_dyestrength.cpp)
target_compile_features(DyeStrengthTests PRIVATE cxx_std_23)
target_include_directories(DyeStrengthTests PRIVATE src)

add_executable(PbrPearlTests tests/test_pbrpearl.cpp)
target_compile_features(PbrPearlTests PRIVATE cxx_std_23)
target_include_directories(PbrPearlTests PRIVATE src)

add_executable(SeamstoneChargeTests tests/test_seamstonecharge.cpp)
target_compile_features(SeamstoneChargeTests PRIVATE cxx_std_23)
target_include_directories(SeamstoneChargeTests PRIVATE src)

add_executable(RuleModelTests tests/test_rulemodel.cpp)
target_compile_features(RuleModelTests PRIVATE cxx_std_23)
target_include_directories(RuleModelTests PRIVATE src)

add_executable(RuleEngineTests
    tests/test_ruleengine.cpp
    src/RuleEngine.cpp)
target_compile_features(RuleEngineTests PRIVATE cxx_std_23)
target_include_directories(RuleEngineTests PRIVATE src)

add_executable(RuleCodecTests
    tests/test_rulecodec.cpp
    src/RuleCodec.cpp)
target_compile_features(RuleCodecTests PRIVATE cxx_std_23)
target_include_directories(RuleCodecTests PRIVATE src)
target_link_libraries(RuleCodecTests PRIVATE JsonCpp::JsonCpp)

add_executable(AdvancedConditionParseTests tests/test_advancedconditionparse.cpp)
target_compile_features(AdvancedConditionParseTests PRIVATE cxx_std_23)
target_include_directories(AdvancedConditionParseTests PRIVATE src)

endif()

if(NOT DEFINED OUTPUT_FOLDER)
    set(OUTPUT_FOLDER "$ENV{TEMP}/fittingroom-unrouted-build")
endif()
set(DLL_FOLDER "${OUTPUT_FOLDER}/SKSE/Plugins")
message(STATUS "FittingRoom deploy folder: ${DLL_FOLDER}")
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${DLL_FOLDER}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${OUTPUT_FOLDER}/Interface/Translations"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_SOURCE_DIR}/dist/Interface/Translations" "${OUTPUT_FOLDER}/Interface/Translations"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_SOURCE_DIR}/dist/FUCKs/Fitting Room" "${OUTPUT_FOLDER}/FUCKs/${FR_DATA_SUBDIR}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:${PROJECT_NAME}>" "${DLL_FOLDER}/$<TARGET_FILE_NAME:${PROJECT_NAME}>"
    VERBATIM)

if(FR_BODY_STUDIO_DEV)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${CMAKE_SOURCE_DIR}/dist/dev/body-studio/settings.ini"
                "${OUTPUT_FOLDER}/FUCKs/Fitting Room/settings.ini"
        VERBATIM)
endif()

# Every suite is registered with CTest by name, with 8 MB of stack as test_outfit's main() holds many Outfits
if(FR_TESTS)
    enable_testing()
    get_property(_fr_all_targets DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" PROPERTY BUILDSYSTEM_TARGETS)
    add_custom_target(FrSuites)
    foreach(_fr_target IN LISTS _fr_all_targets)
        if(_fr_target MATCHES "Tests$")
            target_link_options(${_fr_target} PRIVATE /STACK:8388608)
            add_dependencies(FrSuites ${_fr_target})
            add_test(NAME ${_fr_target} COMMAND ${_fr_target})
        endif()
    endforeach()
endif()
