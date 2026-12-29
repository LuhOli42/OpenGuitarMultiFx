juce_add_console_app(OpenGuitarMultiFx_Tests
  PRODUCT_NAME "OpenGuitarMultiFx Tests"
  BUNDLE_ID "com.openguitarmultifx.OpenGuitarMultiFxTests"
)

target_sources(OpenGuitarMultiFx_Tests PRIVATE
  RunTests.cpp
  SignalGraphTests.cpp
  OutputRouteTests.cpp
  DeviceIoProcessorTests.cpp
  BleMidiParserTests.cpp
  SignalGraphBench.cpp
  EffectRegistryCategoryTests.cpp
  EffectBuildStackTests.cpp
  GuitarPedalSTM32ProcessorTests.cpp
  BypassCrossfadeTests.cpp
  ParamSmoothingTests.cpp
  DeferredReclaimerTests.cpp
  ParameterManagerTests.cpp
  PitchDetectorTests.cpp
  PresetManagerTests.cpp
  PresetLibraryTests.cpp
  PresetSpilloverTests.cpp
  MidiLearnPresetXmlTests.cpp
  SceneMidiTests.cpp
  ExpressionPedalTests.cpp
  BypassPedalXmlTests.cpp
  MasterEqTests.cpp
  OutputLevelTests.cpp
  LoudnessCompensationTests.cpp
  AmpSmoothTests.cpp
  SnapshotPresetXmlTests.cpp
  ThemeTests.cpp
  UpdateCoreTests.cpp
  GateProcessorTests.cpp
  CompressorProcessorTests.cpp
  PositiveGroundBoosterProcessorTests.cpp
  DS1StyleDistortionProcessorTests.cpp
  OD1StyleOverdriveProcessorTests.cpp
  TubeScreamerStyleOverdriveProcessorTests.cpp
  TS9BStyleOverdriveProcessorTests.cpp
  ODB3StyleOverdriveProcessorTests.cpp
  MuTronIIIStyleFilterProcessorTests.cpp
  EnvelopeAutoWahProcessorTests.cpp
  TraceElliotGP12StyleAmplifierProcessorTests.cpp
  NodalCircuitTests.cpp
  TubeCircuitTests.cpp
  ReductionProbe.cpp
  ReducedOrderEquivalenceTests.cpp
  AmpFullVsReducedConsistencyTests.cpp
  AmpReferenceHealthTests.cpp
  EffectCostBench.cpp
  PowerStageAsymBench.cpp
  SagEmulatorTests.cpp
  BassmanStyleAmplifierProcessorTests.cpp
  SuperLeadStyleAmplifierProcessorTests.cpp
  TwinReverbStyleAmplifierProcessorTests.cpp
  DeluxeReverbStyleAmplifierProcessorTests.cpp
  SuperSonicStyleAmplifierProcessorTests.cpp
  JC120StyleAmplifierProcessorTests.cpp
  JTM45StyleAmplifierProcessorTests.cpp
  JCM800StyleAmplifierProcessorTests.cpp
  AC15StyleAmplifierProcessorTests.cpp
  AC30StyleAmplifierProcessorTests.cpp
  TrainwreckExpressStyleAmplifierProcessorTests.cpp
  KometConcordeStyleAmplifierProcessorTests.cpp
  GibsonEH150StyleAmplifierProcessorTests.cpp
  GarnetHerzogStyleAmplifierProcessorTests.cpp
  RiveraKnuckleheadStyleAmplifierProcessorTests.cpp
  DiezelStyleAmplifierProcessorTests.cpp
  MatchlessHC30StyleAmplifierProcessorTests.cpp
  HotCat30StyleAmplifierProcessorTests.cpp
  CarmenGhiaStyleAmplifierProcessorTests.cpp
  Astroverb16StyleAmplifierProcessorTests.cpp
  SLO100StyleAmplifierProcessorTests.cpp
  MarkIICPlusStyleAmplifierProcessorTests.cpp
  DualRectifierStyleAmplifierProcessorTests.cpp
  EVH5150StyleAmplifierProcessorTests.cpp
  ENGLPowerballStyleAmplifierProcessorTests.cpp
  RockerverbStyleAmplifierProcessorTests.cpp
  SVTStyleAmplifierProcessorTests.cpp
  CarrRamblerStyleAmplifierProcessorTests.cpp
  JimKelleyStyleAmplifierProcessorTests.cpp
  DividedBy13FTR37StyleAmplifierProcessorTests.cpp
  DumbleSteelStringStyleAmplifierProcessorTests.cpp
  DumbleODSStyleAmplifierProcessorTests.cpp
  SunnModelTStyleAmplifierProcessorTests.cpp
  FryetteDeliveranceD120StyleAmplifierProcessorTests.cpp
  BognerUberschallStyleAmplifierProcessorTests.cpp
  AmpegB15StyleAmplifierProcessorTests.cpp
  AmpegV4BStyleAmplifierProcessorTests.cpp
  MesaBass400PlusStyleAmplifierProcessorTests.cpp
  Acoustic360StyleAmplifierProcessorTests.cpp
  ChannelKnobMemoryTests.cpp
  BucketBrigadeDelayTests.cpp
  ChorusPedalTests.cpp
  FlangerPedalTests.cpp
  DelayPedalTests.cpp
  PhaserPedalTests.cpp
  VibratoPedalTests.cpp
  OctaveSynthTests.cpp
  PresetChainBench.cpp
  CentaurStyleOverdriveProcessorTests.cpp
  BD2StyleOverdriveProcessorTests.cpp
  BigMuffStyleFuzzProcessorTests.cpp
  BassBigMuffStyleFuzzProcessorTests.cpp
  DarkglassB7KStyleOverdriveProcessorTests.cpp
  SansAmpBDDIStyleOverdriveProcessorTests.cpp
  BossOC2StyleOctaverProcessorTests.cpp
  DT1StyleDistortionProcessorTests.cpp
  ODR1StyleOverdriveProcessorTests.cpp
  OverdriverStyleOverdriveProcessorTests.cpp
  EPStyleBoosterProcessorTests.cpp
  TubeDriverStyleOverdriveProcessorTests.cpp
  MetalZoneStyleDistortionProcessorTests.cpp
  FuzzFaceStyleFuzzProcessorTests.cpp
  ToneBenderStyleFuzzProcessorTests.cpp
  HM2StyleDistortionProcessorTests.cpp
  OpAmpClipperDistortionProcessorTests.cpp
  GuvnorStyleDistortionProcessorTests.cpp
  GuvnorDeathRepro.cpp
  BluesBreakerStyleOverdriveProcessorTests.cpp
  RatStyleDistortionProcessorTests.cpp
  GE7StyleEqualizerProcessorTests.cpp
  GEB7StyleEqualizerProcessorTests.cpp
  ParametricEQProcessorTests.cpp
  RingModProcessorTests.cpp
  NoiseGateTests.cpp
  DynaCompStyleCompressorProcessorTests.cpp
  SqueezerStyleCompressorProcessorTests.cpp
  StudioCompressorTests.cpp
  CrunchBoxStyleDistortionProcessorTests.cpp
  ZendriveStyleOverdriveProcessorTests.cpp
  OCDStyleOverdriveProcessorTests.cpp
  PedalDeathProbe.cpp
  ChainSpikeBench.cpp
  CallbackOverheadBench.cpp
  PitchDetectorRangeTests.cpp
  AmpDynamicsBench.cpp
  AmpPanelPageTests.cpp
  UndoHistoryTests.cpp
  AmpSwitchLevelSurvey.cpp
  AliasStageProbe.cpp
  TubeModelJacobianTests.cpp
  KneeAdaaTests.cpp
  HighGainAliasRegressionTests.cpp
  BjtPortBudgetBench.cpp
  SolverBranchRestartTests.cpp
  CrunchGainSurvey.cpp
  AmpVoicingBench.cpp
  RePrepareTransparencyTests.cpp
  OversampledEffectTests.cpp
  PedalUnityLevelTests.cpp
  AmpAudibleOutputTests.cpp
  PedalDiagnostics.cpp
  NamPedalCompare.cpp
  MixLawTests.cpp
  MultiTypePanelTests.cpp
  NAMProcessorTests.cpp
  DelayProcessorTests.cpp
  TapeDelayProcessorTests.cpp
  ReverbProcessorTests.cpp
  SpringReverbProcessorTests.cpp
  HallReverbProcessorTests.cpp
  PlateReverbProcessorTests.cpp
  RoomReverbProcessorTests.cpp
  AmpInTheRoomTests.cpp
  ShimmerReverbProcessorTests.cpp
  GatedReverbProcessorTests.cpp
  AnalogDelayProcessorTests.cpp
  DualDelayProcessorTests.cpp
  MultiTapDelayProcessorTests.cpp
  TremoloProcessorTests.cpp
  ChorusProcessorTests.cpp
  VibratoProcessorTests.cpp
  FlangerProcessorTests.cpp
  PhaserProcessorTests.cpp
  RotaryProcessorTests.cpp
  UniVibeProcessorTests.cpp
  PitchModProcessorTests.cpp
  FastMathTests.cpp
  GuitarSynthTests.cpp
  PipelineEquivalenceTests.cpp
  PitchShiftProcessorTests.cpp
  OctaverProcessorTests.cpp
  HarmonizerProcessorTests.cpp
  LooperProcessorTests.cpp
  LowSampleRateStabilityTests.cpp
  PingPongDelayProcessorTests.cpp
  ReverseDelayProcessorTests.cpp
  HoldProcessorTests.cpp
)

# The production sources (effects, engine, presets) come compiled once via
# the OpenGuitarMultiFx_Core static library from the root CMakeLists -- this
# target only builds the test TUs themselves.
# (OGMFX_JUCE_IMPL_SOURCES is set in the root CMakeLists; source properties
# are per-directory, so the PCH exemption must be re-applied here.)
set_source_files_properties(${OGMFX_JUCE_IMPL_SOURCES}
  PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_precompile_headers(OpenGuitarMultiFx_Tests PRIVATE
  <juce_audio_processors/juce_audio_processors.h>
  <juce_dsp/juce_dsp.h>
  <juce_gui_basics/juce_gui_basics.h>
  "${CMAKE_CURRENT_SOURCE_DIR}/../Source/Effects/NodalCircuit.h"
)

target_include_directories(OpenGuitarMultiFx_Tests PRIVATE ../Source)

target_compile_definitions(OpenGuitarMultiFx_Tests PRIVATE
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  OGMFX_TEST_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(OpenGuitarMultiFx_Tests PRIVATE
  OpenGuitarMultiFx_Core
  juce::juce_audio_basics
  juce::juce_audio_formats
  juce::juce_audio_processors
  juce::juce_core
  juce::juce_cryptography
  juce::juce_dsp
  juce::juce_events
  juce::juce_recommended_config_flags
  juce::juce_recommended_warning_flags
  nam_core
  chowdsp::chowdsp_wdf
  OpenGuitarMultiFx_Icons
  OpenGuitarMultiFx_IRs
)

# The full suite runs as ONE serial ctest entry on purpose: normal suites
# contain wall-clock perf asserts (realTimeFactor / %CPU bounds) that go
# flaky under parallel CPU contention — keep the native run uncontended.
add_test(NAME OpenGuitarMultiFx_UnitTests COMMAND OpenGuitarMultiFx_Tests)

# Everything except the wall-clock perf suites (categories "Bench" and
# "Probe"): they measure real-time bounds and cannot hold them under
# qemu-aarch64 emulation — the aarch64 CI job runs this set, and perf
# asserts elsewhere go log-only under emulation (Tests/TestEnvironment.h),
# which is what makes parallel sharding safe there.
#
# Registered as 16 shards because the runner is serial AND suite weights are
# lopsided (amp suites carry 10-20 sub-tests each): `ctest --parallel 4`
# backfills as short shards finish, so the makespan tracks total-work/4
# instead of the heaviest 1/N-th — 4 shards stalled on a >40 min straggler,
# 8 still left a ~39 min tail; finer packing shrinks the straggler bound.
foreach (shard RANGE 0 15)
  add_test(NAME OpenGuitarMultiFx_UnitTests_NoPerf.shard${shard}
           COMMAND OpenGuitarMultiFx_Tests --shard ${shard}/16
                   --skip-category Bench --skip-category Probe)
endforeach()

# Offline renderer: WAV in -> one registered effect -> WAV out, for listening sessions
# without launching the app (see RenderFx.cpp for usage).
juce_add_console_app(OpenGuitarMultiFx_RenderFx
  PRODUCT_NAME "OpenGuitarMultiFx RenderFx"
  BUNDLE_ID "com.openguitarmultifx.RenderFx"
)

target_sources(OpenGuitarMultiFx_RenderFx PRIVATE
  RenderFx.cpp
)

target_include_directories(OpenGuitarMultiFx_RenderFx PRIVATE ../Source)

target_compile_definitions(OpenGuitarMultiFx_RenderFx PRIVATE
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
)

target_link_libraries(OpenGuitarMultiFx_RenderFx PRIVATE
  OpenGuitarMultiFx_Core
  juce::juce_audio_basics
  juce::juce_audio_formats
  juce::juce_audio_processors
  juce::juce_core
  juce::juce_cryptography
  juce::juce_dsp
  juce::juce_events
  juce::juce_recommended_config_flags
  juce::juce_recommended_warning_flags
  nam_core
  chowdsp::chowdsp_wdf
  OpenGuitarMultiFx_Icons
  OpenGuitarMultiFx_IRs
)
