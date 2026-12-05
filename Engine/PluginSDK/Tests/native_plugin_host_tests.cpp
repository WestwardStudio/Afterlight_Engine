// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "native_plugin_host.h"

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>
#include <mutex>

#include <gtest/gtest.h>

namespace AE::Plugins::Tests {
namespace {

const std::filesystem::path kValidPluginPath{AE_TEST_PLUGIN_VALID_PATH};
const std::filesystem::path kBadProtocolPluginPath{AE_TEST_PLUGIN_BAD_PROTOCOL_PATH};
const std::filesystem::path kNoEntryPluginPath{AE_TEST_PLUGIN_NO_ENTRY_PATH};
const std::filesystem::path kHostedPluginPath{AE_TEST_PLUGIN_HOSTED_PATH};
const std::filesystem::path kHostedDeniedPluginPath{AE_TEST_PLUGIN_HOSTED_DENIED_PATH};
const std::filesystem::path kHostedFailingPluginPath{AE_TEST_PLUGIN_HOSTED_FAILING_PATH};

NativePluginDescriptor MakeDescriptor() {
    static const char* const capabilities[] = {"test.objects", "test.window"};
    NativePluginDescriptor descriptor;
    descriptor.abiVersion = kNativePluginProtocolVersion;
    descriptor.pluginId = "ae.unit-plugin";
    descriptor.displayName = "Unit Plugin";
    descriptor.versionMajor = 2U;
    descriptor.versionMinor = 3U;
    descriptor.versionPatch = 4U;
    descriptor.requiredEngineProtocol = kNativePluginProtocolVersion;
    descriptor.capabilityIds = capabilities;
    descriptor.capabilityCount = 2U;
    return descriptor;
}

} // namespace

TEST(NativePluginDescriptorValidationTest, ValidDescriptor_CopiesManifest) {
    const NativePluginDescriptor descriptor = MakeDescriptor();
    NativePluginManifest manifest;
    const NativePluginDescriptorResult result = ValidateNativePluginDescriptor(&descriptor, manifest);
    EXPECT_TRUE(result.IsValid());
    EXPECT_EQ(manifest.pluginId, "ae.unit-plugin");
    EXPECT_EQ(manifest.displayName, "Unit Plugin");
    EXPECT_EQ(manifest.version, (NativePluginVersion{2U, 3U, 4U}));
    EXPECT_EQ(manifest.requiredEngineProtocol, kNativePluginProtocolVersion);
    EXPECT_EQ(manifest.capabilityIds, (std::vector<std::string>{"test.objects", "test.window"}));
}

TEST(NativePluginDescriptorValidationTest, NullDescriptor_ResetsManifest) {
    NativePluginManifest manifest{"junk", "Junk", {9U, 9U, 9U}, 9U, {"junk"}};
    const NativePluginDescriptorResult result = ValidateNativePluginDescriptor(nullptr, manifest);
    EXPECT_EQ(result.code, NativePluginDescriptorCode::NullDescriptor);
    EXPECT_EQ(manifest, NativePluginManifest{});
}

TEST(NativePluginDescriptorValidationTest, BadAbiVersion_ReportsUnsupportedAbi) {
    NativePluginDescriptor descriptor = MakeDescriptor();
    descriptor.abiVersion = 99U;
    NativePluginManifest manifest;
    const NativePluginDescriptorResult result = ValidateNativePluginDescriptor(&descriptor, manifest);
    EXPECT_EQ(result.code, NativePluginDescriptorCode::UnsupportedAbi);
    EXPECT_EQ(manifest, NativePluginManifest{});
}

TEST(NativePluginDescriptorValidationTest, NullIdentifier_ReportsInvalidIdentifier) {
    NativePluginDescriptor descriptor = MakeDescriptor();
    descriptor.pluginId = nullptr;
    NativePluginManifest manifest;
    const NativePluginDescriptorResult result = ValidateNativePluginDescriptor(&descriptor, manifest);
    EXPECT_EQ(result.code, NativePluginDescriptorCode::InvalidIdentifier);
}

TEST(NativePluginDescriptorValidationTest, TooManyCapabilities_ReportsLimit) {
    NativePluginDescriptor descriptor = MakeDescriptor();
    descriptor.capabilityCount =
        static_cast<std::uint32_t>(NativePluginRegistry::kMaximumCapabilitiesPerPlugin + 1U);
    NativePluginManifest manifest;
    const NativePluginDescriptorResult result = ValidateNativePluginDescriptor(&descriptor, manifest);
    EXPECT_EQ(result.code, NativePluginDescriptorCode::TooManyCapabilities);
}

TEST(NativePluginDescriptorValidationTest, NullArrayWithCount_ReportsInvalidCapabilityId) {
    NativePluginDescriptor descriptor = MakeDescriptor();
    descriptor.capabilityIds = nullptr;
    NativePluginManifest manifest;
    const NativePluginDescriptorResult result = ValidateNativePluginDescriptor(&descriptor, manifest);
    EXPECT_EQ(result.code, NativePluginDescriptorCode::InvalidCapabilityId);
}

TEST(NativePluginHostTest, LoadValidPlugin_RegistersManifestAndUnloads) {
    NativePluginRegistry registry;
    NativePluginHost host(registry);
    const NativePluginLoadResult loaded = host.Load(kValidPluginPath);
    EXPECT_TRUE(loaded.IsLoaded()) << loaded.message;
    EXPECT_EQ(loaded.pluginId, "ae.test-plugin");
    EXPECT_TRUE(host.IsLoaded("ae.test-plugin"));
    EXPECT_EQ(host.LoadedCount(), 1U);

    const NativePluginManifest* manifest = registry.FindManifest("ae.test-plugin");
    ASSERT_NE(manifest, nullptr);
    EXPECT_EQ(manifest->displayName, "Host Fixture Plugin");
    EXPECT_EQ(manifest->version, (NativePluginVersion{1U, 2U, 3U}));
    EXPECT_EQ(manifest->capabilityIds, (std::vector<std::string>{"test.objects", "test.window"}));

    EXPECT_TRUE(host.Unload("ae.test-plugin"));
    EXPECT_FALSE(host.IsLoaded("ae.test-plugin"));
    EXPECT_EQ(host.LoadedCount(), 0U);
    EXPECT_EQ(registry.FindManifest("ae.test-plugin"), nullptr);
}

TEST(NativePluginHostTest, LoadMissingFile_ReturnsFileNotFound) {
    NativePluginRegistry registry;
    NativePluginHost host(registry);
    const std::filesystem::path missing =
        std::filesystem::temp_directory_path() / "ae-missing-test-plugin.aeplugin";
    const NativePluginLoadResult result = host.Load(missing);
    EXPECT_EQ(result.code, NativePluginLoadCode::FileNotFound);
    EXPECT_EQ(host.LoadedCount(), 0U);
    EXPECT_EQ(registry.GetManifestCount(), 0U);
}

TEST(NativePluginHostTest, LoadLibraryWithoutEntry_ReturnsEntryMissing) {
    NativePluginRegistry registry;
    NativePluginHost host(registry);
    const NativePluginLoadResult result = host.Load(kNoEntryPluginPath);
    EXPECT_EQ(result.code, NativePluginLoadCode::EntryMissing) << result.message;
    EXPECT_EQ(host.LoadedCount(), 0U);
    EXPECT_EQ(registry.GetManifestCount(), 0U);
}

TEST(NativePluginHostTest, LoadBadProtocolPlugin_ReturnsUnsupportedProtocol) {
    NativePluginRegistry registry;
    NativePluginHost host(registry);
    const NativePluginLoadResult result = host.Load(kBadProtocolPluginPath);
    EXPECT_EQ(result.code, NativePluginLoadCode::UnsupportedProtocol) << result.message;
    EXPECT_EQ(host.LoadedCount(), 0U);
    EXPECT_EQ(registry.GetManifestCount(), 0U);
}

TEST(NativePluginHostTest, LoadDuplicatePlugin_RejectsSecondLoad) {
    NativePluginRegistry registry;
    NativePluginHost host(registry);
    EXPECT_TRUE(host.Load(kValidPluginPath).IsLoaded());
    const NativePluginLoadResult second = host.Load(kValidPluginPath);
    EXPECT_EQ(second.code, NativePluginLoadCode::ManifestRejected);
    EXPECT_EQ(host.LoadedCount(), 1U);
    EXPECT_TRUE(host.Unload("ae.test-plugin"));
    EXPECT_FALSE(host.Unload("ae.test-plugin"));
}

TEST(NativePluginHostTest, UnloadUnknownPlugin_ReturnsFalse) {
    NativePluginRegistry registry;
    NativePluginHost host(registry);
    EXPECT_FALSE(host.Unload("ae.never-loaded"));
}

TEST(NativePluginHostTest, OpenScope_BlocksUnloadUntilClosed) {
    NativePluginRegistry registry;
    NativePluginHost host(registry);
    ASSERT_TRUE(host.Load(kValidPluginPath).IsLoaded());
    const std::optional<NativePluginRegistrationScope> scope = registry.OpenScope("ae.test-plugin");
    ASSERT_TRUE(scope.has_value());
    EXPECT_FALSE(host.Unload("ae.test-plugin"));
    EXPECT_TRUE(host.IsLoaded("ae.test-plugin"));
    EXPECT_TRUE(registry.CloseScope(*scope).IsAccepted());
    EXPECT_TRUE(host.Unload("ae.test-plugin"));
}

TEST(NativePluginHostTest, ReloadAfterUnload_Succeeds) {
    NativePluginRegistry registry;
    NativePluginHost host(registry);
    ASSERT_TRUE(host.Load(kValidPluginPath).IsLoaded());
    ASSERT_TRUE(host.Unload("ae.test-plugin"));
    const NativePluginLoadResult reloaded = host.Load(kValidPluginPath);
    EXPECT_TRUE(reloaded.IsLoaded()) << reloaded.message;
    EXPECT_TRUE(host.Unload("ae.test-plugin"));
}

TEST(NativePluginHostTest, LoadExpectedIdMismatch_RejectsWithoutRegistering) {
    NativePluginRegistry registry;
    NativePluginHost host(registry);
    const NativePluginLoadResult mismatch = host.Load(kValidPluginPath, {}, "ae.other-plugin");
    EXPECT_EQ(mismatch.code, NativePluginLoadCode::ManifestRejected);
    EXPECT_FALSE(host.IsLoaded("ae.test-plugin"));
    EXPECT_FALSE(host.IsLoaded("ae.other-plugin"));
    EXPECT_EQ(host.LoadedCount(), 0U);
    EXPECT_EQ(registry.GetManifestCount(), 0U);

    const NativePluginLoadResult matched = host.Load(kValidPluginPath, {}, "ae.test-plugin");
    EXPECT_TRUE(matched.IsLoaded()) << matched.message;
    EXPECT_TRUE(host.Unload("ae.test-plugin"));
}

// ---- ABI 3: the host table, services by id, cleanups ----------------------------------------------------------

/// A service the engine offers in the tests: the plugin calls `note` and the test reads what it was told.
struct TestService final {
    AeServiceHeader header{sizeof(TestService), 1U};
    void (*note)(const char* what) = nullptr;
};

std::vector<std::string>& Notes() {
    static std::vector<std::string> notes;
    return notes;
}

void RecordNote(const char* what) {
    Notes().emplace_back(what);
}

TestService& Service() {
    static TestService service{{sizeof(TestService), 1U}, &RecordNote};
    return service;
}

/// The service every fixture reports through; it needs no capability.
void RegisterServices(PluginServiceRegistry& services) {
    ASSERT_TRUE(services.Register("ae.report.v1", &Service()));
    ASSERT_TRUE(services.Register("ae.test.v1", &Service(), "ae.test.service"));
}

TEST(NativePluginDescriptorV3Test, ValidDescriptorCopiesTheManifest) {
    static const char* const capabilities[] = {"ae.test.service"};
    AePluginDescriptor descriptor{};
    descriptor.abiVersion = AE_PLUGIN_ABI_VERSION;
    descriptor.structSize = sizeof(AePluginDescriptor);
    descriptor.pluginId = "vendor.sample";
    descriptor.displayName = "Sample";
    descriptor.versionMajor = 1U;
    descriptor.requiredEngineProtocol = AE_ENGINE_PROTOCOL_VERSION;
    descriptor.capabilityIds = capabilities;
    descriptor.capabilityCount = 1U;
    NativePluginManifest manifest;
    EXPECT_TRUE(ValidateNativePluginDescriptorV3(&descriptor, manifest).IsValid());
    EXPECT_EQ(manifest.pluginId, "vendor.sample");
    EXPECT_EQ(manifest.capabilityIds, (std::vector<std::string>{"ae.test.service"}));

    descriptor.structSize = 8U;
    EXPECT_EQ(ValidateNativePluginDescriptorV3(&descriptor, manifest).code, NativePluginDescriptorCode::UnsupportedAbi);
    EXPECT_EQ(ValidateNativePluginDescriptorV3(nullptr, manifest).code, NativePluginDescriptorCode::NullDescriptor);
}

TEST(PluginServiceRegistryTest, RegistersFindsAndRefusesBadEntries) {
    PluginServiceRegistry services;
    EXPECT_TRUE(services.Register("ae.test.v1", &Service(), "ae.test.service"));
    EXPECT_FALSE(services.Register("ae.test.v1", &Service())) << "an id is taken once";
    EXPECT_FALSE(services.Register("ae.test", &Service())) << "an id names its major version";
    EXPECT_FALSE(services.Register("Ae.Test.v2", &Service())) << "lower case only";
    EXPECT_FALSE(services.Register("ae.null.v1", nullptr));
    const AeServiceHeader tiny{2U, 1U};
    EXPECT_FALSE(services.Register("ae.tiny.v1", &tiny)) << "the header must hold a header";
    EXPECT_EQ(services.Find("ae.test.v1").requiredCapability, "ae.test.service");
    EXPECT_EQ(services.Find("ae.absent.v1").table, nullptr);
    EXPECT_TRUE(services.Unregister("ae.test.v1"));
    EXPECT_EQ(services.Count(), 0U);
}

TEST(NativePluginHostTest, V3PluginFindsAServiceItDeclaredAndCleansUpOnUnload) {
    Notes().clear();
    PluginServiceRegistry services;
    RegisterServices(services);
    NativePluginRegistry registry;
    NativePluginHost host(registry, &services);
    std::vector<std::string> logged;
    host.SetLogSink([&](int, std::string_view plugin, std::string_view, std::string_view message) {
        logged.push_back(std::string(plugin) + ": " + std::string(message));
    });
    const NativePluginLoadResult loaded = host.Load(kHostedPluginPath);
    ASSERT_TRUE(loaded.IsLoaded()) << loaded.message;
    EXPECT_EQ(Notes(), (std::vector<std::string>{"initialize: service found", "initialize: abi 3"}));
    ASSERT_FALSE(logged.empty());
    EXPECT_NE(logged.front().find("ae.test-hosted"), std::string::npos);

    Notes().clear();
    EXPECT_TRUE(host.Unload("ae.test-hosted"));
    // The plugin's shutdown, then its cleanups last added first, all while the library was still mapped.
    EXPECT_EQ(Notes(), (std::vector<std::string>{"shutdown", "cleanup 2", "cleanup 1"}));
}

TEST(NativePluginHostTest, V3PluginWithoutTheCapabilityIsRefusedTheService) {
    Notes().clear();
    PluginServiceRegistry services;
    RegisterServices(services);
    NativePluginRegistry registry;
    NativePluginHost host(registry, &services);
    std::vector<std::string> logged;
    host.SetLogSink([&](int, std::string_view, std::string_view, std::string_view message) { logged.emplace_back(message); });
    ASSERT_TRUE(host.Load(kHostedDeniedPluginPath).IsLoaded());
    EXPECT_EQ(Notes(), (std::vector<std::string>{"initialize: service missing"}));
    EXPECT_TRUE(std::any_of(logged.begin(), logged.end(),
                            [](const std::string& line) { return line.find("ae.test.service") != std::string::npos; }))
        << "the log names the capability that was missing";
    EXPECT_TRUE(host.Unload("ae.test-hosted-denied"));
}

TEST(NativePluginHostTest, V3InitializeFailureRollsBackWhatWasRegistered) {
    Notes().clear();
    PluginServiceRegistry services;
    RegisterServices(services);
    NativePluginRegistry registry;
    NativePluginHost host(registry, &services);
    const NativePluginLoadResult loaded = host.Load(kHostedFailingPluginPath);
    EXPECT_EQ(loaded.code, NativePluginLoadCode::InitializeFailed);
    EXPECT_EQ(Notes(), (std::vector<std::string>{"initialize: failing", "cleanup 1"})) << "its cleanup ran at once";
    EXPECT_EQ(registry.GetManifestCount(), 0U);
    EXPECT_FALSE(host.IsLoaded("ae.test-hosted-failing"));
}

} // namespace AE::Plugins::Tests
