#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include <RoxApp/RoxApp.h>

#include <RoxLogger/RoxLogger.h>
#include <RoxInput/RoxInput.h>
#include <RoxResources/RoxResources.h>

#include <RoxMath/RoxRay.h>
#include <RoxScene/camera.h>
#include <RoxScene/location.h>
#include <RoxScene/material.h>
#include <RoxScene/mesh.h>
#include <RoxScene/texture.h>

#include <RoxRender/RoxDebugDraw.h>
#include <RoxRender/RoxRender.h>
#include <RoxSystem/RoxSystem.h>

namespace
{
	const std::array<const char*, 7> kModels = {
		"spaceship.nms",
		"cube.nms",
		"crate.nms",
		"Rubik.nms",
		"sniper.nms",
		"obj.nms",
		"cube_2.nms"
	};

	struct SceneItemSpec
	{
		const char* name;
		float pos_x;
		float pos_y;
		float pos_z;
		float target_radius;
		float spin_offset;
	};

	const std::array<SceneItemSpec, 4> kSceneItems = {{
		{ "spaceship.nms", -2.20f,  0.20f, -0.20f, 0.72f,   0.0f },
		{ "crate.nms",     -0.75f, -0.15f,  0.25f, 0.62f,  35.0f },
		{ "Rubik.nms",      0.75f,  0.15f,  0.15f, 0.62f,  70.0f },
		{ "cube.nms",       2.20f, -0.10f, -0.20f, 0.65f, 110.0f }
	}};

	const RoxMath::Vector4 kNoHighlight(0.0f, 0.0f, 0.0f, 0.0f);
	const RoxMath::Vector4 kHoverHighlight(0.25f, 0.85f, 1.0f, 0.35f);
	const RoxMath::Vector4 kSelectedHighlight(1.0f, 0.78f, 0.15f, 0.80f);
}

class testCube : public RoxApp::RoxApp
{
private:
	struct SceneItem
	{
		std::string name;
		RoxMath::Vector3 base_pos;
		RoxMath::Vector3 local_center;
		float scale;
		float spin_offset;
		int loc_idx;

		SceneItem() : scale(1.0f), spin_offset(0.0f), loc_idx(-1) {}
	};

	bool onSplash() override
	{
		RoxRender::setClearColor(0.15f, 0.18f, 0.24f, 1.0f);
		RoxRender::clear(true, true);
		return true;
	}

	void updateCamera()
	{
		RoxScene::camera& cam = RoxScene::get_camera();
		const float y_factor = m_scene_mode ? 0.25f : 0.28f;
		cam.set_pos(0.0f, m_camera_dist * y_factor, m_camera_dist);
		cam.set_rot(RoxMath::Vector3(0.0f, -y_factor, -1.0f));
	}

	void computeLocalBounds(const RoxScene::mesh& mesh, float target_radius,
	                        RoxMath::Vector3& out_center, float& out_scale) const
	{
		out_center = RoxMath::Vector3::zero();
		out_scale = 1.0f;

		if (!mesh.has_aabb())
			return;

		const RoxMath::Aabb& local_aabb = mesh.get_local_aabb();
		out_center = local_aabb.origin;
		const float radius = local_aabb.delta.length();
		out_scale = (radius > 1.0e-4f) ? (target_radius / radius) : 1.0f;
	}

	void prepareMeshMaterials(RoxScene::mesh& mesh)
	{
		for (int i = 0; i < mesh.get_groups_count(); ++i)
		{
			const auto& tex = mesh.get_material(i).get_texture("map_Kd");
			const bool has_tex = tex.isValid() && tex->get_width() > 0;

			auto& mat = mesh.modify_material(i);
			if (has_tex)
			{
				mat.set_param("use_tex", 1.0f, 0.0f, 0.0f, 0.0f);
			}
			else
			{
				mat.set_texture("map_Kd", m_white_tex);
				mat.set_param("use_tex", 0.0f, 0.0f, 0.0f, 0.0f);
			}
			mat.set_param("highlight", kNoHighlight);
		}
	}

	void setMeshHighlight(RoxScene::mesh& mesh, const RoxMath::Vector4& color)
	{
		for (int i = 0; i < mesh.get_groups_count(); ++i)
			mesh.modify_material(i).set_param("highlight", color);
	}

	void refreshHighlights()
	{
		if (m_scene_mode)
		{
			for (size_t i = 0; i < m_scene_items.size(); ++i)
			{
				const int loc_idx = m_scene_items[i].loc_idx;
				if (loc_idx < 0 || loc_idx >= m_location.get_meshes_count())
					continue;

				RoxMath::Vector4 c = kNoHighlight;
				if (loc_idx == m_selected_idx)
					c = kSelectedHighlight;
				else if (loc_idx == m_hovered_idx)
					c = kHoverHighlight;

				setMeshHighlight(m_location.modify_mesh(loc_idx, false), c);
			}
		}
		else if (m_single_mesh.get_groups_count() > 0)
		{
			RoxMath::Vector4 c = kNoHighlight;
			if (m_selected_idx == 0)
				c = kSelectedHighlight;
			else if (m_hovered_idx == 0)
				c = kHoverHighlight;

			setMeshHighlight(m_single_mesh, c);
		}
	}

	const char* getActiveItemName(int idx) const
	{
		if (!m_scene_mode)
			return (idx == 0) ? m_current_mesh_name.c_str() : "none";

		for (size_t i = 0; i < m_scene_items.size(); ++i)
		{
			if (m_scene_items[i].loc_idx == idx)
				return m_scene_items[i].name.c_str();
		}
		return "unknown";
	}

	const RoxScene::mesh* findActiveMesh(int idx) const
	{
		if (!m_scene_mode)
			return (idx == 0) ? &m_single_mesh : nullptr;

		if (idx < 0 || idx >= m_location.get_meshes_count())
			return nullptr;

		return &m_location.get_mesh(idx);
	}

	void applyTransforms()
	{
		if (m_scene_mode)
		{
			for (size_t i = 0; i < m_scene_items.size(); ++i)
			{
				const SceneItem& item = m_scene_items[i];
				if (item.loc_idx < 0 || item.loc_idx >= m_location.get_meshes_count())
					continue;

				const RoxMath::Quaternion rot(
					RoxMath::AngleDeg(15.0f),
					RoxMath::AngleDeg(m_rot + item.spin_offset),
					RoxMath::AngleDeg(0.0f));
				RoxScene::mesh& m = m_location.modify_mesh(item.loc_idx, false);
				m.set_scale(item.scale);
				m.set_rot(rot);
				m.set_pos(item.base_pos - rot.rotate(item.local_center * item.scale));
			}
		}
		else
		{
			const RoxMath::Quaternion rot(
				RoxMath::AngleDeg(15.0f),
				RoxMath::AngleDeg(m_rot),
				RoxMath::AngleDeg(0.0f));
			m_single_mesh.set_scale(m_single_scale);
			m_single_mesh.set_rot(rot);
			m_single_mesh.set_pos(-rot.rotate(m_single_center * m_single_scale));
		}
	}

	void updateTitle(int fps = -1)
	{
		std::ostringstream os;
		if (m_scene_mode)
		{
			os << "Rox Engine Picking - ";
			if (m_selected_idx >= 0)
				os << "Selected: " << getActiveItemName(m_selected_idx);
			else
				os << "Click an object";
		}
		else
		{
			os << "Rox Engine Demo - " << m_current_mesh_name;
			if (m_selected_idx == 0)
				os << " [Selected]";
		}
		if (fps >= 0)
			os << " (" << fps << " fps)";
		setTitle(os.str().c_str());
	}

	bool loadScene()
	{
		m_location.unload();
		m_scene_items.clear();
		m_selected_idx = -1;
		m_hovered_idx = -1;
		m_has_last_hit = false;

		for (size_t i = 0; i < kSceneItems.size(); ++i)
		{
			const SceneItemSpec& spec = kSceneItems[i];
			const int loc_idx = m_location.add_mesh(spec.name, RoxScene::tags(), RoxScene::transform());
			RoxScene::mesh& mesh = m_location.modify_mesh(loc_idx, false);

			SceneItem item;
			item.name = spec.name;
			item.base_pos = RoxMath::Vector3(spec.pos_x, spec.pos_y, spec.pos_z);
			item.spin_offset = spec.spin_offset;
			item.loc_idx = loc_idx;

			computeLocalBounds(mesh, spec.target_radius, item.local_center, item.scale);
			mesh.set_scale(item.scale);
			prepareMeshMaterials(mesh);

			m_scene_items.push_back(item);

			const RoxMath::Aabb& local_aabb = mesh.get_local_aabb();
			std::cout << "[SCENE] Item #" << loc_idx << ": " << item.name
			          << " groups=" << mesh.get_groups_count()
			          << " scale=" << item.scale
			          << " local_origin=(" << local_aabb.origin.x << ", "
			          << local_aabb.origin.y << ", " << local_aabb.origin.z << ")"
			          << std::endl;
		}

		applyTransforms();
		refreshHighlights();
		updateTitle();
		return !m_scene_items.empty();
	}

	bool loadSingleModel(const char* mesh_name)
	{
		if (!mesh_name || !mesh_name[0])
			return false;

		m_selected_idx = -1;
		m_hovered_idx = -1;
		m_has_last_hit = false;

		m_single_mesh.unload();
		if (!m_single_mesh.load(mesh_name))
		{
			std::cerr << "Failed to load NMS mesh file: " << mesh_name << std::endl;
			return false;
		}

		m_current_mesh_name = mesh_name;
		computeLocalBounds(m_single_mesh, 1.2f, m_single_center, m_single_scale);
		m_single_mesh.set_scale(m_single_scale);
		prepareMeshMaterials(m_single_mesh);
		applyTransforms();
		refreshHighlights();
		updateTitle();

		std::cout << "[MODEL] Loaded " << m_current_mesh_name
		          << " groups=" << m_single_mesh.get_groups_count()
		          << " scale=" << m_single_scale << std::endl;
		return true;
	}

	bool loadModelByIndex(int index)
	{
		if (index < 0 || index >= static_cast<int>(kModels.size()))
			return false;

		m_model_index = index;
		return loadSingleModel(kModels[m_model_index]);
	}

	void switchMode(bool scene_mode)
	{
		if (m_scene_mode == scene_mode)
			return;

		m_scene_mode = scene_mode;
		m_selected_idx = -1;
		m_hovered_idx = -1;
		m_has_last_hit = false;
		m_camera_dist = m_scene_mode ? 5.2f : 3.5f;
		updateCamera();

		if (m_scene_mode)
		{
			if (m_scene_items.empty())
				loadScene();
			else
			{
				applyTransforms();
				refreshHighlights();
				updateTitle();
			}
		}
		else
		{
			if (m_single_mesh.get_groups_count() == 0)
				loadModelByIndex(m_model_index);
			else
			{
				applyTransforms();
				refreshHighlights();
				updateTitle();
			}
		}
	}

	RoxMath::Ray buildPickRay(int x, int y) const
	{
		return RoxScene::get_camera().screen_to_ray(
			static_cast<float>(x),
			static_cast<float>(y),
			static_cast<float>(m_viewport_w),
			static_cast<float>(m_viewport_h));
	}

	bool performRaycast(const RoxMath::Ray& ray, int& out_idx, RoxScene::raycast_hit& out_hit) const
	{
		if (m_scene_mode)
			return m_location.raycast(ray, out_idx, out_hit, true);

		if (m_single_mesh.raycast(ray, out_hit, true))
		{
			out_idx = 0;
			return true;
		}

		out_idx = -1;
		return false;
	}

	void renderSelectionDebug()
	{
		m_debug_draw.clear();

		bool has_debug = false;
		if (m_hovered_idx >= 0 && m_hovered_idx != m_selected_idx)
		{
			const RoxScene::mesh* hovered = findActiveMesh(m_hovered_idx);
			if (hovered && hovered->has_aabb())
			{
				m_debug_draw.addAabb(hovered->get_aabb(), RoxMath::Vector4(0.30f, 0.85f, 1.0f, 1.0f));
				has_debug = true;
			}
		}

		if (m_selected_idx >= 0)
		{
			const RoxScene::mesh* selected = findActiveMesh(m_selected_idx);
			if (selected)
			{
				if (selected->has_aabb())
				{
					m_debug_draw.addAabb(selected->get_aabb(), RoxMath::Vector4(1.0f, 0.85f, 0.10f, 1.0f));
					has_debug = true;
				}

				if (m_has_last_hit)
				{
					const RoxScene::transform& tr = selected->internal().get_transform();
					const RoxMath::Vector3 wp = tr.transform_vec(m_last_hit_local_point);
					const RoxMath::Vector3& scale = tr.get_scale();
					RoxMath::Vector3 wn = m_last_hit_local_normal;
					if (fabsf(scale.x) > 1.0e-6f && fabsf(scale.y) > 1.0e-6f && fabsf(scale.z) > 1.0e-6f)
					{
						const RoxMath::Vector3 inv_scale(1.0f / scale.x, 1.0f / scale.y, 1.0f / scale.z);
						wn = tr.get_rot().rotate(m_last_hit_local_normal * inv_scale);
						if (wn.lengthSq() > 1.0e-12f)
							wn.normalize();
					}

					const RoxMath::Vector3 cross_center = wp + wn * 0.015f;
					const float cross_size = 0.10f;
					const RoxMath::Vector4 cross_color(0.20f, 1.0f, 1.0f, 1.0f);
					const RoxMath::Vector4 normal_color(0.20f, 1.0f, 0.30f, 1.0f);

					m_debug_draw.addLine(
						cross_center - RoxMath::Vector3(cross_size, 0.0f, 0.0f),
						cross_center + RoxMath::Vector3(cross_size, 0.0f, 0.0f),
						cross_color);
					m_debug_draw.addLine(
						cross_center - RoxMath::Vector3(0.0f, cross_size, 0.0f),
						cross_center + RoxMath::Vector3(0.0f, cross_size, 0.0f),
						cross_color);
					m_debug_draw.addLine(
						cross_center - RoxMath::Vector3(0.0f, 0.0f, cross_size),
						cross_center + RoxMath::Vector3(0.0f, 0.0f, cross_size),
						cross_color);
					m_debug_draw.addLine(wp, wp + wn * 0.35f, normal_color);
					has_debug = true;
				}
			}
		}

		if (!has_debug)
			return;

		RoxRender::State debug_state;
		debug_state.depth_test = true;
		debug_state.depth_comparison = RoxRender::DepthTest::NOT_GREATER;
		debug_state.zwrite = true;
		debug_state.blend = false;
		debug_state.cull_face = false;
		RoxRender::setState(debug_state);
		RoxRender::setModelViewMatrix(RoxScene::get_camera().get_view_matrix());
		m_debug_draw.draw();
	}

	void onInit() override
	{
		RoxLogger::log() << "Init\n";

		RoxRender::setClearColor(0.15f, 0.18f, 0.24f, 1.0f);
		RoxRender::setClearDepth(1.0f);
		RoxRender::DepthTest::enable(RoxRender::DepthTest::LESS);

		const char* app_path = RoxSystem::getAppPath();
		RoxLogger::log() << "App Path: " << (app_path ? app_path : "") << "\n";

		std::string resources_path = (app_path && app_path[0])
			? (std::string(app_path) + "resources/")
			: "resources/";
		RoxResources::setResourcesPath(resources_path.c_str());

		const unsigned char white_pixel[4] = { 255, 255, 255, 255 };
		m_white_tex.build(white_pixel, 1, 1, RoxRender::RoxTexture::COLOR_RGBA);

		RoxScene::get_camera().set_proj(
			60.0f,
			static_cast<float>(m_viewport_w) / static_cast<float>(m_viewport_h),
			0.1f,
			100.0f);
		updateCamera();

		RoxScene::mesh::register_load_function(RoxScene::mesh::load_nms);

		std::cout << "Controls: Left-Click select object, Tab toggle Scene/Single mode, Left/Right or 1-7 switch model, Space pause rotation, Scroll zoom, Esc quit"
		          << std::endl;

		if (!m_initial_mesh.empty())
		{
			m_scene_mode = false;
			m_camera_dist = 3.5f;
			updateCamera();
			for (int i = 0; i < static_cast<int>(kModels.size()); ++i)
			{
				if (m_initial_mesh == kModels[i])
				{
					m_model_index = i;
					break;
				}
			}
			loadSingleModel(m_initial_mesh.c_str());
		}
		else
		{
			m_scene_mode = true;
			m_camera_dist = 5.2f;
			updateCamera();
			loadScene();
		}
	}

	void onFrame(unsigned int dt) override
	{
		RoxRender::clear(true, true);

		const unsigned int clamped_dt = (dt > 100) ? 100 : dt;
		if (m_auto_rotate)
		{
			m_rot += clamped_dt * 0.04f;
			if (m_rot >= 360.0f)
				m_rot -= 360.0f;
		}

		applyTransforms();

		if (m_scene_mode)
		{
			m_location.update(static_cast<int>(clamped_dt));
			m_location.draw();
		}
		else
		{
			m_single_mesh.update(clamped_dt);
			m_single_mesh.draw();
		}

		renderSelectionDebug();

		static unsigned int fps_counter = 0, fps_update_timer = 0;
		++fps_counter;
		fps_update_timer += dt;
		if (fps_update_timer > 1000)
		{
			updateTitle(static_cast<int>(fps_counter));
			fps_update_timer %= 1000;
			fps_counter = 0;
		}
	}

	void onResize(unsigned int w, unsigned int h) override
	{
		RoxLogger::log() << "on_resize " << w << " " << h << "\n";

		if (!w || !h)
			return;

		m_viewport_w = w;
		m_viewport_h = h;
		RoxScene::get_camera().set_proj(60.0f, float(w) / float(h), 0.1f, 100.0f);
	}

	void onFree() override
	{
		RoxLogger::log() << "on_free\n";

		m_debug_draw.release();
		m_location.unload();
		m_single_mesh.unload();
		m_white_tex.unload();
	}

	void onKeyDown(unsigned int key, bool pressed) override
	{
		RoxLogger::log() << "key " << key << " " << pressed << "\n";

		if (!pressed)
			return;

		if (key == ::RoxInput::KEY_BACK || key == ::RoxInput::KEY_ESCAPE)
		{
			finish();
			return;
		}

		if (key == ::RoxInput::KEY_SPACE)
		{
			m_auto_rotate = !m_auto_rotate;
			return;
		}

		if (key == ::RoxInput::KEY_TAB)
		{
			switchMode(!m_scene_mode);
			return;
		}

		if (key == ::RoxInput::KEY_RIGHT)
		{
			if (m_scene_mode)
				switchMode(false);
			loadModelByIndex((m_model_index + 1) % static_cast<int>(kModels.size()));
			return;
		}

		if (key == ::RoxInput::KEY_LEFT)
		{
			if (m_scene_mode)
				switchMode(false);
			const int count = static_cast<int>(kModels.size());
			loadModelByIndex((m_model_index + count - 1) % count);
			return;
		}

		if (key >= ::RoxInput::KEY_1 && key <= ::RoxInput::KEY_7)
		{
			if (m_scene_mode)
				switchMode(false);
			loadModelByIndex(static_cast<int>(key - ::RoxInput::KEY_1));
			return;
		}
	}

	void onMouseScroll(int dx, int dy) override
	{
		(void)dx;
		m_camera_dist = std::clamp(m_camera_dist - dy * 0.3f, 1.5f, 12.0f);
		updateCamera();
	}

	void onMouseMove(int x, int y) override
	{
		m_mouse_x = x;
		m_mouse_y = y;

		if (m_viewport_w == 0 || m_viewport_h == 0)
			return;

		const RoxMath::Ray ray = buildPickRay(x, y);
		int hover_idx = -1;
		RoxScene::raycast_hit hit;
		if (!performRaycast(ray, hover_idx, hit))
			hover_idx = -1;

		if (hover_idx != m_hovered_idx)
		{
			m_hovered_idx = hover_idx;
			refreshHighlights();
		}
	}

	void onMouseButton(::RoxInput::MOUSE_BOTTON button, bool pressed) override
	{
		if (button == ::RoxInput::MOUSE_BOTTON::MOUSE_LEFT && pressed)
		{
			const RoxMath::Ray ray = buildPickRay(m_mouse_x, m_mouse_y);
			int hit_idx = -1;
			RoxScene::raycast_hit hit;

			if (performRaycast(ray, hit_idx, hit))
			{
				m_selected_idx = hit_idx;
				m_hovered_idx = hit_idx;
				m_has_last_hit = true;

				const RoxScene::mesh* hit_mesh = findActiveMesh(hit_idx);
				if (hit_mesh)
				{
					const RoxScene::transform& tr = hit_mesh->internal().get_transform();
					m_last_hit_local_point = tr.inverse_transform(hit.point);
					RoxMath::Vector3 local_n = tr.get_rot().rotateInv(hit.normal) * tr.get_scale();
					if (local_n.lengthSq() > 1.0e-12f)
						local_n.normalize();
					else
						local_n = RoxMath::Vector3::up();
					m_last_hit_local_normal = local_n;
				}
				else
				{
					m_has_last_hit = false;
				}

				refreshHighlights();
				updateTitle();

				const char* item_name = getActiveItemName(hit_idx);
				const char* group_name = (hit_mesh && hit.group_idx >= 0)
					? hit_mesh->get_group_name(hit.group_idx)
					: "";
				std::cout << std::fixed << std::setprecision(3)
				          << "[PICK] Hit item #" << hit_idx << " (" << item_name << ")"
				          << " group=" << hit.group_idx << " (" << (group_name ? group_name : "") << ")"
				          << " dist=" << hit.distance
				          << " pos=(" << hit.point.x << ", " << hit.point.y << ", " << hit.point.z << ")"
				          << " normal=(" << hit.normal.x << ", " << hit.normal.y << ", " << hit.normal.z << ")"
				          << std::endl;
			}
			else
			{
				m_selected_idx = -1;
				m_has_last_hit = false;
				refreshHighlights();
				updateTitle();

				std::cout << "[PICK] Miss at mouse=(" << m_mouse_x << ", " << m_mouse_y
				          << ") - selection cleared" << std::endl;
			}
		}

		if (button == ::RoxInput::MOUSE_BOTTON::MOUSE_RIGHT && pressed)
			RoxLogger::log() << "Right mouse button pressed\n";

		if (button == ::RoxInput::MOUSE_BOTTON::MOUSE_MIDDLE && pressed)
			RoxLogger::log() << "Middle mouse button pressed\n";
	}

public:
	explicit testCube(const char* initial_mesh = nullptr)
		: m_rot(0.0f),
		  m_camera_dist((initial_mesh && initial_mesh[0]) ? 3.5f : 5.2f),
		  m_single_scale(1.0f),
		  m_model_index(0),
		  m_mouse_x(0),
		  m_mouse_y(0),
		  m_viewport_w(640),
		  m_viewport_h(480),
		  m_selected_idx(-1),
		  m_hovered_idx(-1),
		  m_has_last_hit(false),
		  m_scene_mode(!(initial_mesh && initial_mesh[0])),
		  m_auto_rotate(true),
		  m_initial_mesh(initial_mesh ? initial_mesh : "")
	{
	}

private:
	RoxScene::location m_location;
	std::vector<SceneItem> m_scene_items;

	RoxScene::mesh m_single_mesh;
	RoxScene::texture m_white_tex;
	RoxRender::RoxDebugDraw m_debug_draw;

	RoxMath::Vector3 m_single_center;
	RoxMath::Vector3 m_last_hit_local_point;
	RoxMath::Vector3 m_last_hit_local_normal;
	float m_rot;
	float m_camera_dist;
	float m_single_scale;
	int m_model_index;
	int m_mouse_x;
	int m_mouse_y;
	unsigned int m_viewport_w;
	unsigned int m_viewport_h;
	int m_selected_idx;
	int m_hovered_idx;
	bool m_has_last_hit;
	bool m_scene_mode;
	bool m_auto_rotate;
	std::string m_initial_mesh;
	std::string m_current_mesh_name;
};

int main(int argc, char** argv)
{
	testCube app(argc > 1 ? argv[1] : nullptr);
	RoxLogger::log() << "App Created\n";
	RoxLogger::log() << "Title " << app.getTitle() << "\n";

	app.startWindowed(100, 100, 640, 480, 0);
	RoxLogger::log() << "exit success\n";

	return 0;
}