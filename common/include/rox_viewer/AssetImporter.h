#pragma once

#include "ResourceTree.h"
#include "ViewerResourceProvider.h"

#include <RoxScene/RoxMesh.h>
#include <RoxScene/RoxTexture.h>

#include <cstddef>
#include <filesystem>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace RoxViewer
{

struct ImportedAssetRef
{
    std::string virtual_path;
    std::string abs_path;
    FileKind kind = FileKind::Other;
    bool auto_imported = false;
    bool reloaded = false;
};

struct ResolvedMaterialOverride
{
    int material_index = -1;
    std::string shader_vpath;
    std::vector<std::pair<std::string, std::string>> texture_vpaths;
};

struct ImportResult
{
    bool ok = false;
    std::string error;

    FileKind primary_kind = FileKind::Other;
    std::string primary_virtual_path;
    std::string primary_abs_path;
    bool primary_reloaded = false;

    std::string paired_rms_virtual_path;
    std::string paired_rms_abs_path;
    size_t paired_rms_matched_bones = 0;

    std::vector<std::string> imported_shaders;
    std::vector<std::string> imported_materials;
    std::vector<std::string> imported_textures;
    std::vector<std::string> imported_anims;

    std::string fallback_shader_vpath;
    std::vector<ResolvedMaterialOverride> material_overrides;
    std::vector<ImportedAssetRef> all_imported;
};

class AssetImporter
{
public:
    static ImportResult importFile(ViewerResourceProvider& provider, const std::string& file_path);

    static bool extractRmsBones(const std::filesystem::path& abs_path, std::set<std::string>& out_bones);
    static bool extractRanBones(const std::filesystem::path& abs_path, std::set<std::string>& out_bones);
    static bool extractRanBonesFromResource(const char* resource_name, std::set<std::string>& out_bones);

    static size_t countMatchedBones(const std::set<std::string>& anim_bones,
                                    const std::set<std::string>& skel_bones);
    static size_t countMatchedBones(const std::set<std::string>& anim_bones,
                                    const RoxScene::RoxMesh& mesh);

    static void reloadCachedResources(const ImportResult& res);

    static bool applyShaderToMesh(RoxScene::RoxMesh& mesh,
                                  const std::string& rsh_resource,
                                  int target_group,
                                  const RoxScene::RoxTexture& fallback_white,
                                  bool force_reload,
                                  std::string* out_error = nullptr);

    static void applyImportedMaterialOverrides(RoxScene::RoxMesh& mesh,
                                               const ImportResult& res,
                                               const RoxScene::RoxTexture& fallback_white,
                                               const ViewerResourceProvider& provider);

    static std::string formatImportSummary(const ImportResult& res);
};

} // namespace RoxViewer
