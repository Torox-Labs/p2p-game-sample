#include <rox_viewer/AssetImporter.h>
#include <rox_viewer/ViewerResourceProvider.h>

#include <RoxResources/RoxResources.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace
{
namespace fs = std::filesystem;

int g_failures = 0;

void check(bool cond, const char* expr, const std::string& detail, int line)
{
    if (!cond)
    {
        std::cerr << "[FAIL] line " << line << ": " << expr;
        if (!detail.empty())
            std::cerr << " (" << detail << ")";
        std::cerr << "\n";
        ++g_failures;
    }
}

#define EXPECT_TRUE(cond) check((cond), #cond, "", __LINE__)
#define EXPECT_TRUE_MSG(cond, msg) check((cond), #cond, (msg), __LINE__)

std::string toLower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return s;
}

std::string basenameOf(const std::string& path)
{
    const size_t pos = path.find_last_of("/\\");
    return (pos == std::string::npos) ? path : path.substr(pos + 1);
}

bool containsBasename(const std::vector<std::string>& vec, const std::string& target)
{
    const std::string target_low = toLower(target);
    for (const std::string& item : vec)
    {
        if (toLower(basenameOf(item)) == target_low)
            return true;
    }
    return false;
}

bool verifyReadableViaRoxResources(const std::string& vpath)
{
    RoxMemory::RoxTmpBufferRef buf = RoxResources::readData(vpath.c_str());
    const bool ok = (buf.getData() != nullptr && buf.getSize() > 0);
    buf.free();
    return ok;
}

void writeTextFile(const fs::path& p, const std::string& content)
{
    fs::create_directories(p.parent_path());
    std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
}

void testImportRmsDemoBot(const fs::path& repo_root)
{
    std::cout << "[TEST] testImportRmsDemoBot\n";
    const fs::path base_dir = repo_root / "cube_test_cmake" / "resources";
    const fs::path target = repo_root / "ran_turntable" / "resources" / "demo_bot.rms";

    RoxViewer::ViewerResourceProvider provider;
    provider.setBaseFolder(base_dir.generic_u8string());
    RoxResources::setResourcesProvider(&provider);

    const RoxViewer::ImportResult res = RoxViewer::AssetImporter::importFile(provider, target.generic_u8string());
    EXPECT_TRUE_MSG(res.ok, res.error);
    EXPECT_TRUE(res.primary_kind == RoxViewer::FileKind::Rms);
    EXPECT_TRUE(containsBasename(res.imported_shaders, "demo_bot.rsh"));
    EXPECT_TRUE_MSG(res.imported_anims.size() == 3, "got " + std::to_string(res.imported_anims.size()));
    EXPECT_TRUE(containsBasename(res.imported_anims, "demo_bot_idle.ran"));
    EXPECT_TRUE(containsBasename(res.imported_anims, "demo_bot_walk.ran"));
    EXPECT_TRUE(containsBasename(res.imported_anims, "demo_bot_wave.ran"));
    if (!res.imported_anims.empty())
        EXPECT_TRUE_MSG(toLower(basenameOf(res.imported_anims.front())).find("idle") != std::string::npos,
                        "front anim was " + res.imported_anims.front());

    for (const auto& ref : res.all_imported)
        EXPECT_TRUE_MSG(verifyReadableViaRoxResources(ref.virtual_path), ref.virtual_path);

    RoxResources::setResourcesPath(base_dir.generic_u8string().c_str());
}

void testImportRmsSoldierWithMaterialTxtAndSubdirAnims(const fs::path& repo_root)
{
    std::cout << "[TEST] testImportRmsSoldierWithMaterialTxtAndSubdirAnims\n";
    const fs::path base_dir = repo_root / "cube_test_cmake" / "resources";
    const fs::path target = repo_root / "tps_shooter" / "resources" / "soldier.rms";

    RoxViewer::ViewerResourceProvider provider;
    provider.setBaseFolder(base_dir.generic_u8string());
    RoxResources::setResourcesProvider(&provider);

    const RoxViewer::ImportResult res = RoxViewer::AssetImporter::importFile(provider, target.generic_u8string());
    EXPECT_TRUE_MSG(res.ok, res.error);
    EXPECT_TRUE(res.primary_kind == RoxViewer::FileKind::Rms);
    EXPECT_TRUE(containsBasename(res.imported_materials, "skinned.txt"));
    EXPECT_TRUE(containsBasename(res.imported_shaders, "skinned.rsh"));
    EXPECT_TRUE(!res.material_overrides.empty());
    EXPECT_TRUE(!res.imported_anims.empty());
    if (!res.imported_anims.empty())
    {
        EXPECT_TRUE_MSG(toLower(basenameOf(res.imported_anims.front())) == "idle.ran",
                        "front anim was " + res.imported_anims.front());
    }
    EXPECT_TRUE(containsBasename(res.imported_anims, "walk_fwd.ran"));

    for (const auto& ref : res.all_imported)
        EXPECT_TRUE_MSG(verifyReadableViaRoxResources(ref.virtual_path), ref.virtual_path);

    RoxResources::setResourcesPath(base_dir.generic_u8string().c_str());
}

void testImportRmsWithTextures(const fs::path& repo_root)
{
    std::cout << "[TEST] testImportRmsWithTextures\n";
    const fs::path base_dir = repo_root / "ran_turntable" / "resources";
    const fs::path target = repo_root / "cube_test_cmake" / "resources" / "cube.rms";

    RoxViewer::ViewerResourceProvider provider;
    provider.setBaseFolder(base_dir.generic_u8string());
    RoxResources::setResourcesProvider(&provider);

    const RoxViewer::ImportResult res = RoxViewer::AssetImporter::importFile(provider, target.generic_u8string());
    EXPECT_TRUE_MSG(res.ok, res.error);
    EXPECT_TRUE(res.primary_kind == RoxViewer::FileKind::Rms);
    EXPECT_TRUE(containsBasename(res.imported_materials, "obj.txt"));
    EXPECT_TRUE(containsBasename(res.imported_shaders, "obj.rsh"));
    EXPECT_TRUE(containsBasename(res.imported_textures, "wall.tga"));

    for (const auto& ref : res.all_imported)
        EXPECT_TRUE_MSG(verifyReadableViaRoxResources(ref.virtual_path), ref.virtual_path);

    RoxResources::setResourcesPath(base_dir.generic_u8string().c_str());
}

void testImportRanAutoImportsSiblingRms(const fs::path& repo_root)
{
    std::cout << "[TEST] testImportRanAutoImportsSiblingRms\n";
    const fs::path base_dir = repo_root / "cube_test_cmake" / "resources";
    const fs::path target = repo_root / "ran_turntable" / "resources" / "demo_bot_walk.ran";

    RoxViewer::ViewerResourceProvider provider;
    provider.setBaseFolder(base_dir.generic_u8string());
    RoxResources::setResourcesProvider(&provider);

    const RoxViewer::ImportResult res = RoxViewer::AssetImporter::importFile(provider, target.generic_u8string());
    EXPECT_TRUE_MSG(res.ok, res.error);
    EXPECT_TRUE(res.primary_kind == RoxViewer::FileKind::Ran);
    EXPECT_TRUE_MSG(toLower(basenameOf(res.paired_rms_virtual_path)) == "demo_bot.rms",
                    "paired was " + res.paired_rms_virtual_path);
    EXPECT_TRUE(res.paired_rms_matched_bones > 0);
    EXPECT_TRUE(containsBasename(res.imported_shaders, "demo_bot.rsh"));
    EXPECT_TRUE(verifyReadableViaRoxResources(res.paired_rms_virtual_path));
    EXPECT_TRUE(verifyReadableViaRoxResources(res.primary_virtual_path));

    RoxResources::setResourcesPath(base_dir.generic_u8string().c_str());
}

void testImportRanFromAnimsSubdirAutoImportsParentRms(const fs::path& repo_root)
{
    std::cout << "[TEST] testImportRanFromAnimsSubdirAutoImportsParentRms\n";
    const fs::path base_dir = repo_root / "cube_test_cmake" / "resources";
    const fs::path target = repo_root / "tps_shooter" / "resources" / "anims" / "walk_fwd.ran";

    RoxViewer::ViewerResourceProvider provider;
    provider.setBaseFolder(base_dir.generic_u8string());
    RoxResources::setResourcesProvider(&provider);

    const RoxViewer::ImportResult res = RoxViewer::AssetImporter::importFile(provider, target.generic_u8string());
    EXPECT_TRUE_MSG(res.ok, res.error);
    EXPECT_TRUE(res.primary_kind == RoxViewer::FileKind::Ran);
    EXPECT_TRUE_MSG(toLower(basenameOf(res.paired_rms_virtual_path)) == "soldier.rms",
                    "paired was " + res.paired_rms_virtual_path);
    EXPECT_TRUE(res.paired_rms_matched_bones > 0);
    EXPECT_TRUE(containsBasename(res.imported_materials, "skinned.txt"));
    EXPECT_TRUE(containsBasename(res.imported_shaders, "skinned.rsh"));
    EXPECT_TRUE(verifyReadableViaRoxResources(res.paired_rms_virtual_path));
    EXPECT_TRUE(verifyReadableViaRoxResources(res.primary_virtual_path));

    RoxResources::setResourcesPath(base_dir.generic_u8string().c_str());
}

void testImportRshIncludesAndReloadAndCollision(const fs::path& repo_root)
{
    std::cout << "[TEST] testImportRshIncludesAndReloadAndCollision\n";
    const fs::path base_dir = repo_root / "cube_test_cmake" / "resources";
    const fs::path tmp_root = fs::temp_directory_path() / "rox_viewer_importer_test_tmp";
    std::error_code ec;
    fs::remove_all(tmp_root, ec);

    const fs::path dir_a = tmp_root / "pack_a";
    const fs::path dir_b = tmp_root / "pack_b";
    writeTextFile(dir_a / "inc.rsh", "@all\n// include A\n");
    writeTextFile(dir_a / "shared.rsh", "@include \"inc.rsh\"\n@vertex\nvoid main() {}\n@fragment\nvoid main() {}\n");
    writeTextFile(dir_b / "shared.rsh", "@vertex\nvoid main() { /* B */ }\n@fragment\nvoid main() {}\n");

    RoxViewer::ViewerResourceProvider provider;
    provider.setBaseFolder(base_dir.generic_u8string());
    RoxResources::setResourcesProvider(&provider);

    const RoxViewer::ImportResult res_a = RoxViewer::AssetImporter::importFile(
        provider, (dir_a / "shared.rsh").generic_u8string());
    EXPECT_TRUE_MSG(res_a.ok, res_a.error);
    EXPECT_TRUE(!res_a.primary_reloaded);
    EXPECT_TRUE(containsBasename(res_a.imported_shaders, "inc.rsh"));
    EXPECT_TRUE(res_a.primary_virtual_path == "imported/shared.rsh");
    EXPECT_TRUE(provider.isVirtualPath("imported/inc.rsh"));
    EXPECT_TRUE(verifyReadableViaRoxResources("imported/inc.rsh"));

    const RoxViewer::ImportResult res_b = RoxViewer::AssetImporter::importFile(
        provider, (dir_b / "shared.rsh").generic_u8string());
    EXPECT_TRUE_MSG(res_b.ok, res_b.error);
    EXPECT_TRUE(!res_b.primary_reloaded);
    EXPECT_TRUE_MSG(res_b.primary_virtual_path != res_a.primary_virtual_path,
                    "collision not disambiguated: " + res_b.primary_virtual_path);
    EXPECT_TRUE(verifyReadableViaRoxResources(res_a.primary_virtual_path));
    EXPECT_TRUE(verifyReadableViaRoxResources(res_b.primary_virtual_path));

    // Confirm pack_a content wasn't clobbered by pack_b
    {
        RoxMemory::RoxTmpBufferRef buf_a = RoxResources::readData(res_a.primary_virtual_path.c_str());
        const std::string text_a(static_cast<const char*>(buf_a.getData()), buf_a.getSize());
        buf_a.free();
        EXPECT_TRUE(text_a.find("@include \"inc.rsh\"") != std::string::npos);

        RoxMemory::RoxTmpBufferRef buf_b = RoxResources::readData(res_b.primary_virtual_path.c_str());
        const std::string text_b(static_cast<const char*>(buf_b.getData()), buf_b.getSize());
        buf_b.free();
        EXPECT_TRUE(text_b.find("/* B */") != std::string::npos);
    }

    // Re-importing pack_a returns the same virtual path and marks primary_reloaded = true
    const RoxViewer::ImportResult res_a2 = RoxViewer::AssetImporter::importFile(
        provider, (dir_a / "shared.rsh").generic_u8string());
    EXPECT_TRUE(res_a2.ok);
    EXPECT_TRUE(res_a2.primary_reloaded);
    EXPECT_TRUE(res_a2.primary_virtual_path == res_a.primary_virtual_path);

    // clearImported leaves base resources intact
    provider.clearImported();
    EXPECT_TRUE(provider.getImportedEntries().empty());
    EXPECT_TRUE(!provider.isVirtualPath(res_a.primary_virtual_path));
    EXPECT_TRUE(provider.has("spaceship.rms"));

    RoxResources::setResourcesPath(base_dir.generic_u8string().c_str());
    fs::remove_all(tmp_root, ec);
}

} // namespace

int main(int argc, char** argv)
{
    const fs::path repo_root = (argc >= 2 && argv[1] && argv[1][0])
        ? fs::path(argv[1])
        : fs::current_path();

    if (!fs::exists(repo_root / "ran_turntable" / "resources" / "demo_bot.rms"))
    {
        std::cerr << "ERROR: Pass path to p2p-game-sample repo root as argv[1]\n";
        return 2;
    }

    testImportRmsDemoBot(repo_root);
    testImportRmsSoldierWithMaterialTxtAndSubdirAnims(repo_root);
    testImportRmsWithTextures(repo_root);
    testImportRanAutoImportsSiblingRms(repo_root);
    testImportRanFromAnimsSubdirAutoImportsParentRms(repo_root);
    testImportRshIncludesAndReloadAndCollision(repo_root);

    if (g_failures > 0)
    {
        std::cerr << "FAILED: " << g_failures << " assertion(s) failed.\n";
        return 1;
    }
    std::cout << "ALL 6 TESTS PASSED.\n";
    return 0;
}
