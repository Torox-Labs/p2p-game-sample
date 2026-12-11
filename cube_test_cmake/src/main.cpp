#include <algorithm>
#include <array>
#include <cfloat>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>

#include <RoxApp/RoxApp.h>

#include <RoxLogger/RoxLogger.h>
#include <RoxInput/RoxInput.h>
#include <RoxMemory/RoxTmpBuffers.h>
#include <RoxResources/RoxResources.h>

#include <RoxScene/camera.h>
#include <RoxScene/material.h>
#include <RoxScene/mesh.h>
#include <RoxScene/texture.h>

#include <RoxRender/RoxRender.h>
#include <RoxFormats/RoxMesh.h>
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
}

class testCube : public RoxApp::RoxApp
{
private:
	bool onSplash() override
	{
		RoxRender::setClearColor(0.15f, 0.18f, 0.24f, 1.0f);
		RoxRender::clear(true, true);
		return true;
	}

	void updateCamera()
	{
		RoxScene::camera& cam = RoxScene::get_camera();
		cam.set_pos(0.0f, m_camera_dist * 0.28f, m_camera_dist);
		cam.set_rot(RoxMath::Vector3(0.0f, -0.28f, -1.0f));
	}

	void computeMeshBounds(const char* mesh_name)
	{
		m_mesh_center = RoxMath::Vector3::zero();
		m_mesh_scale = 1.0f;

		RoxMemory::RoxTmpBufferScoped buf(RoxResources::readData(mesh_name));
		if (!buf.getSize())
		{
			m_mesh.set_scale(m_mesh_scale);
			return;
		}

		RoxFormats::nms nms_file;
		if (!nms_file.read_chunks_info(buf.getData(), buf.getSize()))
		{
			m_mesh.set_scale(m_mesh_scale);
			return;
		}

		for (size_t c = 0; c < nms_file.chunks.size(); ++c)
		{
			if (nms_file.chunks[c].type != RoxFormats::nms::mesh_data)
				continue;

			RoxFormats::nms_mesh_chunk chunk;
			if (!chunk.read_header(nms_file.chunks[c].data, nms_file.chunks[c].size, nms_file.version))
				break;

			int pos_offset = -1;
			for (size_t e = 0; e < chunk.elements.size(); ++e)
			{
				const auto& elem = chunk.elements[e];
				if (elem.type == RoxFormats::nms_mesh_chunk::pos &&
					elem.data_type == RoxFormats::nms_mesh_chunk::float32 &&
					elem.dimension >= 3)
				{
					pos_offset = static_cast<int>(elem.offset);
					break;
				}
			}

			if (pos_offset < 0 || !chunk.vertices_data || chunk.verts_count == 0)
				break;

			RoxMath::Vector3 min_pt(FLT_MAX, FLT_MAX, FLT_MAX);
			RoxMath::Vector3 max_pt(-FLT_MAX, -FLT_MAX, -FLT_MAX);
			const unsigned char* base = static_cast<const unsigned char*>(chunk.vertices_data);

			for (unsigned int v = 0; v < chunk.verts_count; ++v)
			{
				float p[3];
				std::memcpy(p, base + static_cast<size_t>(v) * chunk.vertex_stride + pos_offset, sizeof(p));
				min_pt.x = std::min(min_pt.x, p[0]);
				min_pt.y = std::min(min_pt.y, p[1]);
				min_pt.z = std::min(min_pt.z, p[2]);
				max_pt.x = std::max(max_pt.x, p[0]);
				max_pt.y = std::max(max_pt.y, p[1]);
				max_pt.z = std::max(max_pt.z, p[2]);
			}

			m_mesh_center = (min_pt + max_pt) * 0.5f;
			const float radius = ((max_pt - min_pt) * 0.5f).length();
			m_mesh_scale = (radius > 1e-4f) ? (1.2f / radius) : 1.0f;
			m_mesh.set_scale(m_mesh_scale);
			return;
		}

		m_mesh.set_scale(m_mesh_scale);
	}

	void prepareMeshMaterials()
	{
		for (int i = 0; i < m_mesh.get_groups_count(); ++i)
		{
			const auto& tex = m_mesh.get_material(i).get_texture("map_Kd");
			const bool has_tex = tex.isValid() && tex->get_width() > 0;

			auto& mat = m_mesh.modify_material(i);
			if (has_tex)
			{
				mat.set_param("use_tex", 1.0f, 0.0f, 0.0f, 0.0f);
			}
			else
			{
				mat.set_texture("map_Kd", m_white_tex);
				mat.set_param("use_tex", 0.0f, 0.0f, 0.0f, 0.0f);
			}
		}
	}

	void printMeshDebugInfo() const
	{
		std::cout << "============= Materials Debug (" << m_current_mesh_name << ") ===============\n";
		for (int i = 0; i < m_mesh.get_groups_count(); ++i)
		{
			std::cout << "Group " << i << ": " << m_mesh.get_group_name(i) << std::endl;
			const auto& material = m_mesh.get_material(i);
			std::cout << "  Material properties:" << std::endl;
			std::cout << "    Name: " << material.get_name() << std::endl;

			std::cout << "    Passes: " << material.get_passes_count() << std::endl;
			for (int p = 0; p < material.get_passes_count(); ++p)
				std::cout << "      Pass " << p << ": " << material.get_pass_name(p) << std::endl;

			std::cout << "    Textures: " << material.get_textures_count() << std::endl;
			for (int t = 0; t < material.get_textures_count(); ++t)
				std::cout << "      Texture " << t << ": " << material.get_texture_semantics(t) << std::endl;

			std::cout << "    Params: " << material.get_params_count() << std::endl;
			for (int param_idx = 0; param_idx < material.get_params_count(); ++param_idx)
				std::cout << "      Param " << param_idx << ": " << material.get_param_name(param_idx) << std::endl;
		}

		RoxLogger::log() << "Groups count: " << m_mesh.get_groups_count()
			<< " name: " << m_mesh.get_name()
			<< " center: (" << m_mesh_center.x << ", " << m_mesh_center.y << ", " << m_mesh_center.z << ")"
			<< " scale: " << m_mesh_scale << "\n";
	}

	bool loadModel(const char* mesh_name)
	{
		if (!mesh_name || !mesh_name[0])
			return false;

		m_mesh.unload();
		if (!m_mesh.load(mesh_name))
		{
			std::cerr << "Failed to load NMS mesh file: " << mesh_name << std::endl;
			return false;
		}

		m_current_mesh_name = mesh_name;
		computeMeshBounds(mesh_name);
		prepareMeshMaterials();
		printMeshDebugInfo();

		setTitle(("Rox Engine Demo - " + m_current_mesh_name).c_str());
		return true;
	}

	bool loadModelByIndex(int index)
	{
		if (index < 0 || index >= static_cast<int>(kModels.size()))
			return false;

		m_model_index = index;
		return loadModel(kModels[m_model_index]);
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

		updateCamera();

		RoxScene::mesh::register_load_function(RoxScene::mesh::load_nms);

		std::cout << "Controls: Left/Right or 1-7 switch models, Space pause rotation, Scroll zoom, Esc quit\n";

		if (!m_initial_mesh.empty())
		{
			for (int i = 0; i < static_cast<int>(kModels.size()); ++i)
			{
				if (m_initial_mesh == kModels[i])
				{
					m_model_index = i;
					break;
				}
			}
			loadModel(m_initial_mesh.c_str());
		}
		else
		{
			loadModelByIndex(m_model_index);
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

		const RoxMath::Quaternion rot(RoxMath::AngleDeg(15.0f), RoxMath::AngleDeg(m_rot), RoxMath::AngleDeg(0.0f));
		m_mesh.set_rot(rot);
		m_mesh.set_pos(-rot.rotate(m_mesh_center * m_mesh_scale));

		m_mesh.draw();

		static unsigned int fps_counter = 0, fps_update_timer = 0;
		++fps_counter;
		fps_update_timer += dt;
		if (fps_update_timer > 1000)
		{
			std::ostringstream os;
			os << "Rox Engine Demo - " << m_current_mesh_name << " (" << fps_counter << " fps)";
			setTitle(os.str().c_str());

			fps_update_timer %= 1000;
			fps_counter = 0;
		}
	}

	void onResize(unsigned int w, unsigned int h) override
	{
		RoxLogger::log() << "on_resize " << w << " " << h << "\n";

		if (!w || !h)
			return;

		RoxScene::get_camera().set_proj(60.0f, float(w) / float(h), 0.1f, 100.0f);
	}

	void onFree() override
	{
		RoxLogger::log() << "on_free\n";

		m_mesh.unload();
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

		if (key == ::RoxInput::KEY_RIGHT)
		{
			loadModelByIndex((m_model_index + 1) % static_cast<int>(kModels.size()));
			return;
		}

		if (key == ::RoxInput::KEY_LEFT)
		{
			const int count = static_cast<int>(kModels.size());
			loadModelByIndex((m_model_index + count - 1) % count);
			return;
		}

		if (key >= ::RoxInput::KEY_1 && key <= ::RoxInput::KEY_7)
		{
			loadModelByIndex(static_cast<int>(key - ::RoxInput::KEY_1));
			return;
		}
	}

	void onMouseScroll(int dx, int dy) override
	{
		(void)dx;
		m_camera_dist = std::clamp(m_camera_dist - dy * 0.3f, 1.5f, 10.0f);
		updateCamera();
	}

	void onMouseMove(int x, int y) override
	{
		(void)x;
		(void)y;
	}

	void onMouseButton(::RoxInput::MOUSE_BOTTON button, bool pressed) override
	{
		if (button == ::RoxInput::MOUSE_BOTTON::MOUSE_RIGHT && pressed)
			RoxLogger::log() << "Right mouse button pressed\n";

		if (button == ::RoxInput::MOUSE_BOTTON::MOUSE_MIDDLE && pressed)
			RoxLogger::log() << "Middle mouse button pressed\n";
	}

public:
	explicit testCube(const char* initial_mesh = nullptr)
		: m_rot(0.0f),
		  m_camera_dist(3.5f),
		  m_mesh_scale(1.0f),
		  m_model_index(0),
		  m_auto_rotate(true),
		  m_initial_mesh(initial_mesh ? initial_mesh : "")
	{
	}

private:
	RoxScene::mesh m_mesh;
	RoxScene::texture m_white_tex;

	RoxMath::Vector3 m_mesh_center;
	float m_rot;
	float m_camera_dist;
	float m_mesh_scale;
	int m_model_index;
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