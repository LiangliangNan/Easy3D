#include <easy3d/core/vec.h>
#include <easy3d/core/model.h>
#include <easy3d/renderer/drawable.h>
#include <easy3d/renderer/render_settings.h>
#include <easy3d/renderer/camera.h>
#include <easy3d/viewer/viewer.h>

#include <memory>
#include <vector>

#include <pybind11/functional.h> // For std::function binding
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>


#ifndef BINDER_PYBIND11_TYPE_CASTER
	#define BINDER_PYBIND11_TYPE_CASTER
	PYBIND11_DECLARE_HOLDER_TYPE(T, std::shared_ptr<T>, false)
	PYBIND11_DECLARE_HOLDER_TYPE(T, T*, false)
	PYBIND11_MAKE_OPAQUE(std::shared_ptr<void>)
#endif

// easy3d::Viewer file:easy3d/viewer/viewer.h line:60
struct PyCallBack_easy3d_Viewer : public easy3d::Viewer {
	using easy3d::Viewer::Viewer;

	easy3d::Model* add_model(const std::string& file_name, bool create_drawables, bool fit_scene) override {
		PYBIND11_OVERRIDE(easy3d::Model*, easy3d::Viewer, add_model, file_name, create_drawables, fit_scene);
	}
	easy3d::Model* add_model(std::shared_ptr<easy3d::Model> model, bool create_drawables, bool fit_scene) override {
		PYBIND11_OVERRIDE(easy3d::Model*, easy3d::Viewer, add_model, model, create_drawables, fit_scene);
	}
	easy3d::Drawable* add_drawable(std::shared_ptr<easy3d::Drawable> drawable) override {
		PYBIND11_OVERRIDE(easy3d::Drawable*, easy3d::Viewer, add_drawable, drawable);
	}

	void exit() override {
		pybind11::gil_scoped_acquire gil;
		pybind11::function overload = pybind11::get_overload(static_cast<const easy3d::Viewer *>(this), "exit");
		if (overload) {
			auto o = overload.operator()<pybind11::return_value_policy::reference>();
			if (pybind11::detail::cast_is_temporary_value_reference<void>::value) {
				static pybind11::detail::override_caster_t<void> caster;
				return pybind11::detail::cast_ref<void>(std::move(o), caster);
			}
			return pybind11::detail::cast_safe<void>(std::move(o));
		}
		return Viewer::exit();
	}
	bool open() override {
		pybind11::gil_scoped_acquire gil;
		pybind11::function overload = pybind11::get_overload(static_cast<const easy3d::Viewer *>(this), "open");
		if (overload) {
			auto o = overload.operator()<pybind11::return_value_policy::reference>();
			if (pybind11::detail::cast_is_temporary_value_reference<bool>::value) {
				static pybind11::detail::override_caster_t<bool> caster;
				return pybind11::detail::cast_ref<bool>(std::move(o), caster);
			}
			return pybind11::detail::cast_safe<bool>(std::move(o));
		}
		return Viewer::open();
	}
	bool save() const override {
		pybind11::gil_scoped_acquire gil;
		pybind11::function overload = pybind11::get_overload(static_cast<const easy3d::Viewer *>(this), "save");
		if (overload) {
			auto o = overload.operator()<pybind11::return_value_policy::reference>();
			if (pybind11::detail::cast_is_temporary_value_reference<bool>::value) {
				static pybind11::detail::override_caster_t<bool> caster;
				return pybind11::detail::cast_ref<bool>(std::move(o), caster);
			}
			return pybind11::detail::cast_safe<bool>(std::move(o));
		}
		return Viewer::save();
	}
	bool snapshot() const override {
		pybind11::gil_scoped_acquire gil;
		pybind11::function overload = pybind11::get_overload(static_cast<const easy3d::Viewer *>(this), "snapshot");
		if (overload) {
			auto o = overload.operator()<pybind11::return_value_policy::reference>();
			if (pybind11::detail::cast_is_temporary_value_reference<bool>::value) {
				static pybind11::detail::override_caster_t<bool> caster;
				return pybind11::detail::cast_ref<bool>(std::move(o), caster);
			}
			return pybind11::detail::cast_safe<bool>(std::move(o));
		}
		return Viewer::snapshot();
	}
	using _binder_ret_0 = easy3d::Vec<3, float>;
    easy3d::vec3 point_under_pixel(int x, int y, bool& found) const override {
        pybind11::gil_scoped_acquire gil;
        auto callback = pybind11::get_override(static_cast<const easy3d::Viewer*>(this), "point_under_pixel");
        if (callback) {
            auto result = callback(x, y).cast<pybind11::tuple>();
            found = result[1].cast<bool>();
            return result[0].cast<easy3d::vec3>();
        }
        return Viewer::point_under_pixel(x, y, found);
    }
	void draw() const override {
        PYBIND11_OVERRIDE(void, easy3d::Viewer, draw);
    }
    bool snapshot(const std::string& file, float scale, int samples, int bg, bool expand) const override {
        PYBIND11_OVERRIDE(bool, easy3d::Viewer, snapshot, file, scale, samples, bg, expand);
    }
	void init() override {
		pybind11::gil_scoped_acquire gil;
		pybind11::function overload = pybind11::get_overload(static_cast<const easy3d::Viewer *>(this), "init");
		if (overload) {
			auto o = overload.operator()<pybind11::return_value_policy::reference>();
			if (pybind11::detail::cast_is_temporary_value_reference<void>::value) {
				static pybind11::detail::override_caster_t<void> caster;
				return pybind11::detail::cast_ref<void>(std::move(o), caster);
			}
			return pybind11::detail::cast_safe<void>(std::move(o));
		}
		return Viewer::init();
	}
	void pre_draw() override {
		pybind11::gil_scoped_acquire gil;
		pybind11::function overload = pybind11::get_overload(static_cast<const easy3d::Viewer *>(this), "pre_draw");
		if (overload) {
			auto o = overload.operator()<pybind11::return_value_policy::reference>();
			if (pybind11::detail::cast_is_temporary_value_reference<void>::value) {
				static pybind11::detail::override_caster_t<void> caster;
				return pybind11::detail::cast_ref<void>(std::move(o), caster);
			}
			return pybind11::detail::cast_safe<void>(std::move(o));
		}
		return Viewer::pre_draw();
	}
	void post_draw() override {
		pybind11::gil_scoped_acquire gil;
		pybind11::function overload = pybind11::get_overload(static_cast<const easy3d::Viewer *>(this), "post_draw");
		if (overload) {
			auto o = overload.operator()<pybind11::return_value_policy::reference>();
			if (pybind11::detail::cast_is_temporary_value_reference<void>::value) {
				static pybind11::detail::override_caster_t<void> caster;
				return pybind11::detail::cast_ref<void>(std::move(o), caster);
			}
			return pybind11::detail::cast_safe<void>(std::move(o));
		}
		return Viewer::post_draw();
	}
	void post_resize(int a0, int a1) override {
		pybind11::gil_scoped_acquire gil;
		pybind11::function overload = pybind11::get_overload(static_cast<const easy3d::Viewer *>(this), "post_resize");
		if (overload) {
			auto o = overload.operator()<pybind11::return_value_policy::reference>(a0, a1);
			if (pybind11::detail::cast_is_temporary_value_reference<void>::value) {
				static pybind11::detail::override_caster_t<void> caster;
				return pybind11::detail::cast_ref<void>(std::move(o), caster);
			}
			return pybind11::detail::cast_safe<void>(std::move(o));
		}
		return Viewer::post_resize(a0, a1);
	}
	bool mouse_press_event(int a0, int a1, int a2, int a3) override {
		pybind11::gil_scoped_acquire gil;
		pybind11::function overload = pybind11::get_overload(static_cast<const easy3d::Viewer *>(this), "mouse_press_event");
		if (overload) {
			auto o = overload.operator()<pybind11::return_value_policy::reference>(a0, a1, a2, a3);
			if (pybind11::detail::cast_is_temporary_value_reference<bool>::value) {
				static pybind11::detail::override_caster_t<bool> caster;
				return pybind11::detail::cast_ref<bool>(std::move(o), caster);
			}
			return pybind11::detail::cast_safe<bool>(std::move(o));
		}
		return Viewer::mouse_press_event(a0, a1, a2, a3);
	}
	bool mouse_release_event(int a0, int a1, int a2, int a3) override {
		pybind11::gil_scoped_acquire gil;
		pybind11::function overload = pybind11::get_overload(static_cast<const easy3d::Viewer *>(this), "mouse_release_event");
		if (overload) {
			auto o = overload.operator()<pybind11::return_value_policy::reference>(a0, a1, a2, a3);
			if (pybind11::detail::cast_is_temporary_value_reference<bool>::value) {
				static pybind11::detail::override_caster_t<bool> caster;
				return pybind11::detail::cast_ref<bool>(std::move(o), caster);
			}
			return pybind11::detail::cast_safe<bool>(std::move(o));
		}
		return Viewer::mouse_release_event(a0, a1, a2, a3);
	}
	bool mouse_drag_event(int a0, int a1, int a2, int a3, int a4, int a5) override {
		pybind11::gil_scoped_acquire gil;
		pybind11::function overload = pybind11::get_overload(static_cast<const easy3d::Viewer *>(this), "mouse_drag_event");
		if (overload) {
			auto o = overload.operator()<pybind11::return_value_policy::reference>(a0, a1, a2, a3, a4, a5);
			if (pybind11::detail::cast_is_temporary_value_reference<bool>::value) {
				static pybind11::detail::override_caster_t<bool> caster;
				return pybind11::detail::cast_ref<bool>(std::move(o), caster);
			}
			return pybind11::detail::cast_safe<bool>(std::move(o));
		}
		return Viewer::mouse_drag_event(a0, a1, a2, a3, a4, a5);
	}
	bool mouse_free_move_event(int a0, int a1, int a2, int a3, int a4) override {
		pybind11::gil_scoped_acquire gil;
		pybind11::function overload = pybind11::get_overload(static_cast<const easy3d::Viewer *>(this), "mouse_free_move_event");
		if (overload) {
			auto o = overload.operator()<pybind11::return_value_policy::reference>(a0, a1, a2, a3, a4);
			if (pybind11::detail::cast_is_temporary_value_reference<bool>::value) {
				static pybind11::detail::override_caster_t<bool> caster;
				return pybind11::detail::cast_ref<bool>(std::move(o), caster);
			}
			return pybind11::detail::cast_safe<bool>(std::move(o));
		}
		return Viewer::mouse_free_move_event(a0, a1, a2, a3, a4);
	}
	bool mouse_scroll_event(int a0, int a1, int a2, int a3) override {
		pybind11::gil_scoped_acquire gil;
		pybind11::function overload = pybind11::get_overload(static_cast<const easy3d::Viewer *>(this), "mouse_scroll_event");
		if (overload) {
			auto o = overload.operator()<pybind11::return_value_policy::reference>(a0, a1, a2, a3);
			if (pybind11::detail::cast_is_temporary_value_reference<bool>::value) {
				static pybind11::detail::override_caster_t<bool> caster;
				return pybind11::detail::cast_ref<bool>(std::move(o), caster);
			}
			return pybind11::detail::cast_safe<bool>(std::move(o));
		}
		return Viewer::mouse_scroll_event(a0, a1, a2, a3);
	}
	bool char_input_event(unsigned int a0) override {
		pybind11::gil_scoped_acquire gil;
		pybind11::function overload = pybind11::get_overload(static_cast<const easy3d::Viewer *>(this), "char_input_event");
		if (overload) {
			auto o = overload.operator()<pybind11::return_value_policy::reference>(a0);
			if (pybind11::detail::cast_is_temporary_value_reference<bool>::value) {
				static pybind11::detail::override_caster_t<bool> caster;
				return pybind11::detail::cast_ref<bool>(std::move(o), caster);
			}
			return pybind11::detail::cast_safe<bool>(std::move(o));
		}
		return Viewer::char_input_event(a0);
	}
	bool key_press_event(int a0, int a1) override {
		pybind11::gil_scoped_acquire gil;
		pybind11::function overload = pybind11::get_overload(static_cast<const easy3d::Viewer *>(this), "key_press_event");
		if (overload) {
			auto o = overload.operator()<pybind11::return_value_policy::reference>(a0, a1);
			if (pybind11::detail::cast_is_temporary_value_reference<bool>::value) {
				static pybind11::detail::override_caster_t<bool> caster;
				return pybind11::detail::cast_ref<bool>(std::move(o), caster);
			}
			return pybind11::detail::cast_safe<bool>(std::move(o));
		}
		return Viewer::key_press_event(a0, a1);
	}
	bool key_release_event(int a0, int a1) override {
		pybind11::gil_scoped_acquire gil;
		pybind11::function overload = pybind11::get_overload(static_cast<const easy3d::Viewer *>(this), "key_release_event");
		if (overload) {
			auto o = overload.operator()<pybind11::return_value_policy::reference>(a0, a1);
			if (pybind11::detail::cast_is_temporary_value_reference<bool>::value) {
				static pybind11::detail::override_caster_t<bool> caster;
				return pybind11::detail::cast_ref<bool>(std::move(o), caster);
			}
			return pybind11::detail::cast_safe<bool>(std::move(o));
		}
		return Viewer::key_release_event(a0, a1);
	}
	bool drop_event(const class std::vector<std::string> & a0) override {
		pybind11::gil_scoped_acquire gil;
		pybind11::function overload = pybind11::get_overload(static_cast<const easy3d::Viewer *>(this), "drop_event");
		if (overload) {
			auto o = overload.operator()<pybind11::return_value_policy::reference>(a0);
			if (pybind11::detail::cast_is_temporary_value_reference<bool>::value) {
				static pybind11::detail::override_caster_t<bool> caster;
				return pybind11::detail::cast_ref<bool>(std::move(o), caster);
			}
			return pybind11::detail::cast_safe<bool>(std::move(o));
		}
		return Viewer::drop_event(a0);
	}
	bool focus_event(bool a0) override {
		pybind11::gil_scoped_acquire gil;
		pybind11::function overload = pybind11::get_overload(static_cast<const easy3d::Viewer *>(this), "focus_event");
		if (overload) {
			auto o = overload.operator()<pybind11::return_value_policy::reference>(a0);
			if (pybind11::detail::cast_is_temporary_value_reference<bool>::value) {
				static pybind11::detail::override_caster_t<bool> caster;
				return pybind11::detail::cast_ref<bool>(std::move(o), caster);
			}
			return pybind11::detail::cast_safe<bool>(std::move(o));
		}
		return Viewer::focus_event(a0);
	}
	void callback_event_resize(int a0, int a1) override {
		pybind11::gil_scoped_acquire gil;
		pybind11::function overload = pybind11::get_overload(static_cast<const easy3d::Viewer *>(this), "callback_event_resize");
		if (overload) {
			auto o = overload.operator()<pybind11::return_value_policy::reference>(a0, a1);
			if (pybind11::detail::cast_is_temporary_value_reference<void>::value) {
				static pybind11::detail::override_caster_t<void> caster;
				return pybind11::detail::cast_ref<void>(std::move(o), caster);
			}
			return pybind11::detail::cast_safe<void>(std::move(o));
		}
		return Viewer::callback_event_resize(a0, a1);
	}
};

void bind_easy3d_viewer_viewer(pybind11::module_& m)
{
    pybind11::class_<easy3d::DeviceOptions>(m, "DeviceOptions")
            .def(pybind11::init<>())
            .def_readwrite("validation", &easy3d::DeviceOptions::validation)
            .def_readwrite("sync_validation", &easy3d::DeviceOptions::sync_validation)
            .def_readwrite("profiling", &easy3d::DeviceOptions::profiling)
            .def_readwrite("use_native_large_points", &easy3d::DeviceOptions::use_native_large_points)
            .def_readwrite("device_name", &easy3d::DeviceOptions::device_name)
            .def_readwrite("major", &easy3d::DeviceOptions::major)
            .def_readwrite("minor", &easy3d::DeviceOptions::minor)
            .def_readwrite("depth_bits", &easy3d::DeviceOptions::depth_bits)
            .def_readwrite("stencil_bits", &easy3d::DeviceOptions::stencil_bits);

    { // easy3d::Viewer file:easy3d/viewer/viewer.h line:60
        pybind11::class_<easy3d::Viewer, std::shared_ptr<easy3d::Viewer>, PyCallBack_easy3d_Viewer> cl(m, "Viewer",
                R"doc(
                    The built-in Easy3D viewer.
                    Easy3D is really easy to use. To use the viewer, simply create an instance of Viewer, and call the run() method, e.g.,
                        >>> viewer = easy3d.Viewer()
                        >>> viewer.run()
                    The default Easy3D viewer can be easily extended by deriving your enhanced viewer from it
                    by re-implementing some of its functions (see the documentation of Viewer).
                    )doc"
        );

        // C++ takes the window settings as a WindowOptions struct; the keyword
        // arguments stay, so easy3d.Viewer("t", width=1600, samples=4) is unchanged.
        // The factory returns the trampoline alias, which is what py::init<Args...> did
        // implicitly by constructing Alias<Class> in place: a lambda returning
        // easy3d::Viewer* would instead have to move it into an alias, and Viewer is not
        // movable. Python-side subclasses (tests/python/rendering.py) need the alias.
        cl.def(pybind11::init([](const std::string& title, int width, int height, int samples, bool full_screen,
                                bool visible, bool resizable, const easy3d::DeviceOptions& options) {
            easy3d::WindowOptions window;
            window.width = width;
            window.height = height;
            window.samples = samples;
            window.full_screen = full_screen;
            window.visible = visible;
            window.resizable = resizable;
            return new PyCallBack_easy3d_Viewer(title, window, options);
        }),
               pybind11::arg("title") = "Easy3D Viewer", pybind11::arg("width") = 800,
               pybind11::arg("height") = 600, pybind11::arg("samples") = 1,
               pybind11::arg("full_screen") = false, pybind11::arg("visible") = true,
               pybind11::arg("resizable") = true, pybind11::arg("options") = easy3d::DeviceOptions{});

//		cl.def( pybind11::init( [](PyCallBack_easy3d_Viewer const &o){ return new PyCallBack_easy3d_Viewer(o); } ) );
//		cl.def( pybind11::init( [](easy3d::Viewer const &o){ return new easy3d::Viewer(o); } ) );

		pybind11::enum_<easy3d::Viewer::Key>(cl, "Key", pybind11::arithmetic(), "The keys. Currently only a limited number of commonly used keys are supported.")
			.value("KEY_UNKNOWN", easy3d::Viewer::KEY_UNKNOWN)
			.value("KEY_0", easy3d::Viewer::KEY_0)
			.value("KEY_1", easy3d::Viewer::KEY_1)
			.value("KEY_2", easy3d::Viewer::KEY_2)
			.value("KEY_3", easy3d::Viewer::KEY_3)
			.value("KEY_4", easy3d::Viewer::KEY_4)
			.value("KEY_5", easy3d::Viewer::KEY_5)
			.value("KEY_6", easy3d::Viewer::KEY_6)
			.value("KEY_7", easy3d::Viewer::KEY_7)
			.value("KEY_8", easy3d::Viewer::KEY_8)
			.value("KEY_9", easy3d::Viewer::KEY_9)
			.value("KEY_A", easy3d::Viewer::KEY_A)
			.value("KEY_B", easy3d::Viewer::KEY_B)
			.value("KEY_C", easy3d::Viewer::KEY_C)
			.value("KEY_D", easy3d::Viewer::KEY_D)
			.value("KEY_E", easy3d::Viewer::KEY_E)
			.value("KEY_F", easy3d::Viewer::KEY_F)
			.value("KEY_G", easy3d::Viewer::KEY_G)
			.value("KEY_H", easy3d::Viewer::KEY_H)
			.value("KEY_I", easy3d::Viewer::KEY_I)
			.value("KEY_J", easy3d::Viewer::KEY_J)
			.value("KEY_K", easy3d::Viewer::KEY_K)
			.value("KEY_L", easy3d::Viewer::KEY_L)
			.value("KEY_M", easy3d::Viewer::KEY_M)
			.value("KEY_N", easy3d::Viewer::KEY_N)
			.value("KEY_O", easy3d::Viewer::KEY_O)
			.value("KEY_P", easy3d::Viewer::KEY_P)
			.value("KEY_Q", easy3d::Viewer::KEY_Q)
			.value("KEY_R", easy3d::Viewer::KEY_R)
			.value("KEY_S", easy3d::Viewer::KEY_S)
			.value("KEY_T", easy3d::Viewer::KEY_T)
			.value("KEY_U", easy3d::Viewer::KEY_U)
			.value("KEY_V", easy3d::Viewer::KEY_V)
			.value("KEY_W", easy3d::Viewer::KEY_W)
			.value("KEY_X", easy3d::Viewer::KEY_X)
			.value("KEY_Y", easy3d::Viewer::KEY_Y)
			.value("KEY_Z", easy3d::Viewer::KEY_Z)
			.value("KEY_RIGHT", easy3d::Viewer::KEY_RIGHT)
			.value("KEY_LEFT", easy3d::Viewer::KEY_LEFT)
			.value("KEY_DOWN", easy3d::Viewer::KEY_DOWN)
			.value("KEY_UP", easy3d::Viewer::KEY_UP)
			.value("KEY_F1", easy3d::Viewer::KEY_F1)
			.value("KEY_F2", easy3d::Viewer::KEY_F2)
			.value("KEY_F3", easy3d::Viewer::KEY_F3)
			.value("KEY_F4", easy3d::Viewer::KEY_F4)
			.value("KEY_F5", easy3d::Viewer::KEY_F5)
			.value("KEY_F6", easy3d::Viewer::KEY_F6)
			.value("KEY_F7", easy3d::Viewer::KEY_F7)
			.value("KEY_F8", easy3d::Viewer::KEY_F8)
			.value("KEY_F9", easy3d::Viewer::KEY_F9)
			.value("KEY_SPACE", easy3d::Viewer::KEY_SPACE)
			.value("KEY_COMMA", easy3d::Viewer::KEY_COMMA)
			.value("KEY_MINUS", easy3d::Viewer::KEY_MINUS)
			.value("KEY_PERIOD", easy3d::Viewer::KEY_PERIOD)
			.value("KEY_SLASH", easy3d::Viewer::KEY_SLASH)
			.value("KEY_SEMICOLON", easy3d::Viewer::KEY_SEMICOLON)
			.value("KEY_EQUAL", easy3d::Viewer::KEY_EQUAL)
			.value("KEY_LEFT_BRACKET", easy3d::Viewer::KEY_LEFT_BRACKET)
			.value("KEY_BACKSLASH", easy3d::Viewer::KEY_BACKSLASH)
			.value("KEY_RIGHT_BRACKET", easy3d::Viewer::KEY_RIGHT_BRACKET)
			.value("KEY_LEFT_SHIFT", easy3d::Viewer::KEY_LEFT_SHIFT)
			.value("KEY_LEFT_CONTROL", easy3d::Viewer::KEY_LEFT_CONTROL)
			.value("KEY_LEFT_ALT", easy3d::Viewer::KEY_LEFT_ALT)
			.value("KEY_LEFT_SUPER", easy3d::Viewer::KEY_LEFT_SUPER)
			.value("KEY_RIGHT_SHIFT", easy3d::Viewer::KEY_RIGHT_SHIFT)
			.value("KEY_RIGHT_CONTROL", easy3d::Viewer::KEY_RIGHT_CONTROL)
			.value("KEY_RIGHT_ALT", easy3d::Viewer::KEY_RIGHT_ALT)
			.value("KEY_RIGHT_SUPER", easy3d::Viewer::KEY_RIGHT_SUPER)
			.export_values();


		pybind11::enum_<easy3d::Viewer::Modifier>(cl, "Modifier", pybind11::arithmetic(), "The key modifiers. Currently only Shift, Ctrl, and Alt are supported.")
			.value("MODIF_NONE", easy3d::Viewer::MODIF_NONE)
			.value("MODIF_SHIFT", easy3d::Viewer::MODIF_SHIFT)
			.value("MODIF_CTRL", easy3d::Viewer::MODIF_CTRL)
			.value("MODIF_ALT", easy3d::Viewer::MODIF_ALT)
			.export_values();


		pybind11::enum_<easy3d::Viewer::Button>(cl, "Button", pybind11::arithmetic(), "Mouse buttons. ")
			.value("BUTTON_LEFT", easy3d::Viewer::BUTTON_LEFT)
			.value("BUTTON_RIGHT", easy3d::Viewer::BUTTON_RIGHT)
			.value("BUTTON_MIDDLE", easy3d::Viewer::BUTTON_MIDDLE)
			.export_values();

		pybind11::class_<easy3d::Viewer::PickResult>(cl, "PickResult")
                .def_readonly("model", &easy3d::Viewer::PickResult::model)
                .def_readonly("drawable", &easy3d::Viewer::PickResult::drawable)
                .def_readonly("primitive", &easy3d::Viewer::PickResult::primitive)
                .def_readonly("face_index", &easy3d::Viewer::PickResult::face_index)
                .def_readonly("position", &easy3d::Viewer::PickResult::position)
                .def_readonly("depth", &easy3d::Viewer::PickResult::depth)
                .def("__bool__", [](const easy3d::Viewer::PickResult& self) { return bool(self.drawable); });

		cl.def_readwrite("animation_func_", &easy3d::Viewer::animation_func_);
		cl.def("run", [](easy3d::Viewer &o) -> int { return o.run(); }, "");
		cl.def("run", (int (easy3d::Viewer::*)(bool)) &easy3d::Viewer::run, "Run the viewer.\n \n\n See all contents within the screen? If true, the entire scene (i.e., all models) will be\n      centered on the screen at a proper scale.\n\nC++: easy3d::Viewer::run(bool) --> int", pybind11::arg("see_all"));
        cl.def("run_frames", &easy3d::Viewer::run_frames, pybind11::arg("frames"));
        cl.def("fit_screen", &easy3d::Viewer::fit_screen, pybind11::arg("model") = nullptr);
        cl.def("world_to_window", &easy3d::Viewer::world_to_window);
        cl.def("window_to_world", &easy3d::Viewer::window_to_world);
        cl.def("world_to_pixel", &easy3d::Viewer::world_to_pixel);
        cl.def("pixel_to_world", &easy3d::Viewer::pixel_to_world);
        cl.def("samples", &easy3d::Viewer::samples);
		cl.def("exit", (void (easy3d::Viewer::*)()) &easy3d::Viewer::exit, "Terminate the viewer.\n\nC++: easy3d::Viewer::exit() --> void");
		cl.def("set_title", (void (easy3d::Viewer::*)(const std::string &)) &easy3d::Viewer::set_title, "Set the window title of the viewer.\n \n\n The string of the title.\n\nC++: easy3d::Viewer::set_title(const std::string &) --> void", pybind11::arg("title"));
		cl.def("title", (const std::string & (easy3d::Viewer::*)() const) &easy3d::Viewer::title, "Query the window title of the viewer.\n \n\n The string of the window title.\n\nC++: easy3d::Viewer::title() const --> const std::string &", pybind11::return_value_policy::automatic);
		cl.def("resize", (void (easy3d::Viewer::*)(int, int)) &easy3d::Viewer::resize, "Set/Change the viewer size.\n \n\n The requested width/height (in pixels) of the viewer.\n\nC++: easy3d::Viewer::resize(int, int) --> void", pybind11::arg("w"), pybind11::arg("h"));
		cl.def("width", (int (easy3d::Viewer::*)() const) &easy3d::Viewer::width, "Returns the width of the viewer/window.\n\nC++: easy3d::Viewer::width() const --> int");
		cl.def("height", (int (easy3d::Viewer::*)() const) &easy3d::Viewer::height, "Returns the height of the viewer/window.\n\nC++: easy3d::Viewer::height() const --> int");
		cl.def("viewer_size", (void (easy3d::Viewer::*)(int &, int &) const) &easy3d::Viewer::viewer_size, "Queries the size of the viewer/window.\n\nC++: easy3d::Viewer::viewer_size(int &, int &) const --> void", pybind11::arg("w"), pybind11::arg("h"));
		cl.def("framebuffer_width", (int (easy3d::Viewer::*)() const) &easy3d::Viewer::framebuffer_width, "Returns the width of the framebuffer, which is identical to: width() * dpi_scaling().\n\nC++: easy3d::Viewer::framebuffer_width() const --> int");
		cl.def("framebuffer_height", (int (easy3d::Viewer::*)() const) &easy3d::Viewer::framebuffer_height, "Returns the height of the framebuffer, which is identical to: height() * dpi_scaling().\n\nC++: easy3d::Viewer::framebuffer_height() const --> int");
		cl.def("framebuffer_size", (void (easy3d::Viewer::*)(int &, int &) const) &easy3d::Viewer::framebuffer_size, "Queries the size of the framebuffer.\n\nC++: easy3d::Viewer::framebuffer_size(int &, int &) const --> void", pybind11::arg("w"), pybind11::arg("h"));
		cl.def("set_position", (void (easy3d::Viewer::*)(int, int)) &easy3d::Viewer::set_position, "Sets the position of the content area of the viewer.\n \n\n This function sets the position, in screen coordinates, of the upper-left corner of the content\n      area of the viewer. If the viewer is a full screen window, this function does nothing.\n  \n\n The x-coordinate of the upper-left corner of the content area.\n  \n\n The y-coordinate of the upper-left corner of the content area.\n  \n\n This function must only be called from the main thread.\n\nC++: easy3d::Viewer::set_position(int, int) --> void", pybind11::arg("xpos"), pybind11::arg("ypos"));
		cl.def("samples", (int (easy3d::Viewer::*)() const) &easy3d::Viewer::samples, "Query the actual samples of the viewer.\n \n\n The requested sample may not be supported by the context or graphics driver. This\n       method returns the actual samples that the viewer supports.\n\nC++: easy3d::Viewer::samples() const --> int");
		cl.def("supported_sample_count", (int (easy3d::Viewer::*)(int) const) &easy3d::Viewer::supported_sample_count, "Step a sample-count request down to what this viewer can render.\n \n\n Returns the largest power of two that is at most the request and supported here, and\n       never less than 1, the count that means no multisampling. snapshot(), capture()\n       and the constructors resolve their count the same way, so the answer is the count\n       that will be used.\n\nC++: easy3d::Viewer::supported_sample_count(int) const --> int", pybind11::arg("requested"));
		cl.def("supported_sample_mask", &easy3d::Viewer::supported_sample_mask, "The multisample counts that can be rendered here, as flags holding their numeric\n       values (1, 2, 4, ... are flagged by 1, 2, 4), always including 1. Querying does not\n       warn, so this is what an interface lists the choices from - note that a flag holds\n       a count, not a bit position, so masking with 3 succeeds even when three samples\n       are unavailable.\n\nC++: easy3d::Viewer::supported_sample_mask() const --> unsigned");
		cl.def("dpi_scaling", (float (easy3d::Viewer::*)() const) &easy3d::Viewer::dpi_scaling, "Query the scaling factor for high DPI devices (e.g., MackBook pro).\n \n\n The high DPI scaling factor.\n\nC++: easy3d::Viewer::dpi_scaling() const --> float");
		cl.def("set_background_color", (void (easy3d::Viewer::*)(const class easy3d::Vec<4, float> &)) &easy3d::Viewer::set_background_color, "Set the background color of the viewer\n \n\n The background color.\n\nC++: easy3d::Viewer::set_background_color(const class easy3d::Vec<4, float> &) --> void", pybind11::arg("c"));
		cl.def("background_color", (const class easy3d::Vec<4, float> & (easy3d::Viewer::*)() const) &easy3d::Viewer::background_color, "Query the background color of the viewer.\n \n\n The background color of the viewer\n\nC++: easy3d::Viewer::background_color() const --> const class easy3d::Vec<4, float> &", pybind11::return_value_policy::automatic);
		cl.def("open", (bool (easy3d::Viewer::*)()) &easy3d::Viewer::open, "Open a model (PointCloud/SurfaceMesh/Graph) from a file into the viewer. On\n        success, the viewer will be in charge of the memory management of the model.\n \n\n This method loads a model into the viewer. Internally, it will pop up a file\n          dialog for the user to navigate to the file. After loading the model, the\n          necessary drawables (e.g., \"vertices\" for point clouds, \"faces\" for surface\n          meshes, and \"edges\" and \"vertices\" for graphs) will be created for visualization.\n \n\n true on success and false otherwise.\n\nC++: easy3d::Viewer::open() --> bool");
		cl.def("save", (bool (easy3d::Viewer::*)() const) &easy3d::Viewer::save, "Save the active model (if exists) to a file.\n \n\n This method saves the active model to a file. Internally, it will pop up a file\n          dialog for specifying the file name.\n \n\n true on success and false otherwise.\n\nC++: easy3d::Viewer::save() const --> bool");

        cl.def("add_model", [](easy3d::Viewer& self, const std::string& file_name, bool create_drawables, bool fit_scene) {
                   auto* added = self.add_model(file_name, create_drawables, fit_scene);
                   for (const auto& model : self.models())
                       if (model.get() == added) return model;
                   return std::shared_ptr<easy3d::Model>();
               },
               pybind11::arg("file_name"), pybind11::arg("create_drawables") = true,
               pybind11::arg("fit_scene") = true, "Add a model from a file to the viewer.");

        cl.def("add_model", [](easy3d::Viewer &self, std::shared_ptr<easy3d::Model> model, bool create_drawables, bool fit_scene) {
                   return self.add_model(model, create_drawables, fit_scene) ? model : nullptr;
               }, pybind11::arg("model"), pybind11::arg("create_drawables") = true, pybind11::arg("fit_scene") = true,
               R"doc(
                    Add an existing model to the viewer to be visualized.
                    Parameters:
                        model (Model): The model to add.
                    Returns:
                        Model or None: The model, or None if it could not be added.
                    The viewer and the returned Python object share ownership.
                )doc");

        cl.def("add_drawable", [](easy3d::Viewer &self, std::shared_ptr<easy3d::Drawable> drawable) {
                   return self.add_drawable(drawable) ? drawable : nullptr;
               }, pybind11::arg("drawable"),
               R"doc(
                    Add a drawable to the viewer to be visualized.
                    Parameters:
                        drawable (Drawable): The drawable to add.
                    Returns:
                        Drawable or None: The drawable, or None if it could not be added.
                    The viewer and the returned Python object share ownership.
                )doc");

        cl.def("models", [](const easy3d::Viewer& self) { return self.models(); },
               pybind11::return_value_policy::automatic);
        cl.def("drawables", [](const easy3d::Viewer& self) { return self.drawables(); },
               pybind11::return_value_policy::automatic);
        cl.def("current_model", [](const easy3d::Viewer& self) { return self.current_model(); },
               pybind11::return_value_policy::reference_internal);
        cl.def("set_current_model", [](easy3d::Viewer& self, easy3d::Model* model) {
            return self.set_current_model(model);
        }, pybind11::arg("model"));
        cl.def("delete_model", &easy3d::Viewer::delete_model, pybind11::arg("model"));
        cl.def("delete_drawable", &easy3d::Viewer::delete_drawable, pybind11::arg("drawable"));
		cl.def("clear_scene", (void (easy3d::Viewer::*)()) &easy3d::Viewer::clear_scene, "Delete all visual contents of the viewer (all models and drawables).\n\nC++: easy3d::Viewer::clear_scene() --> void");
		cl.def("update", (void (easy3d::Viewer::*)()) &easy3d::Viewer::update, "Update the display (i.e., repaint).\n \n\n This method is used to update the display of the rendering. Client should call\n          it when your data/view is changed.\n\nC++: easy3d::Viewer::update() const --> void");

        cl.def("camera", (class easy3d::Camera* (easy3d::Viewer::*)()) &easy3d::Viewer::camera, "Returns the camera used by the viewer", pybind11::return_value_policy::reference_internal);
        cl.def("camera", (const class easy3d::Camera* (easy3d::Viewer::*)() const) &easy3d::Viewer::camera, "Returns the camera used by the viewer", pybind11::return_value_policy::reference_internal);

        cl.def("snapshot", (bool (easy3d::Viewer::*)() const) &easy3d::Viewer::snapshot, "Take a snapshot of the screen and save it to a file.\n \n\n This method takes a snapshot of the screen and saves the snapshot into an image file.\n          Internally, it will pop up a file dialog for specifying the file name.\n \n\n true on success and false otherwise.\n\nC++: easy3d::Viewer::snapshot() const --> bool");
		cl.def("snapshot", [](easy3d::Viewer const &o, const std::string & a0) -> bool { return o.snapshot(a0); }, "", pybind11::arg("file_name"));
		cl.def("snapshot", [](easy3d::Viewer const &o, const std::string & a0, float const & a1) -> bool { return o.snapshot(a0, a1); }, "", pybind11::arg("file_name"), pybind11::arg("scaling"));
		cl.def("snapshot", [](easy3d::Viewer const &o, const std::string & a0, float const & a1, int const & a2) -> bool { return o.snapshot(a0, a1, a2); }, "", pybind11::arg("file_name"), pybind11::arg("scaling"), pybind11::arg("samples"));
		cl.def("snapshot", [](easy3d::Viewer const &o, const std::string & a0, float const & a1, int const & a2, int const & a3) -> bool { return o.snapshot(a0, a1, a2, a3); }, "", pybind11::arg("file_name"), pybind11::arg("scaling"), pybind11::arg("samples"), pybind11::arg("back_ground"));
		cl.def("snapshot", (bool (easy3d::Viewer::*)(const std::string &, float, int, int, bool) const) &easy3d::Viewer::snapshot, "Take a snapshot of the screen and save it to an image file. Supported image format: png, jpg, bmp, and tga.\n \n\n This function renders the scene into a framebuffer and takes a snapshot of the framebuffer.\n      It allows the snapshot image to have a dimension different from the viewer, and it has no limit on the\n      image size (if memory allows).\n \n\n The image file name.\n \n\n The scaling factor that determines the size of the image (default to 1.0, using the viewer size), i.e., \n      image_width = viewer_width * scaling;\n      image_height = viewer_height * scaling;\n \n\n The required number of samples for antialiased rendering (which can be different from\n      that of the default framebuffer). The default value is 4.\n \n\n Determines the background color. 0: current color; 1: white; 2: transparent.\n \n\n Expand the frustum to ensure the image aspect ratio.\n \n\n true on success and false otherwise.\n\nC++: easy3d::Viewer::snapshot(const std::string &, float, int, int, bool) const --> bool", pybind11::arg("file_name"), pybind11::arg("scaling"), pybind11::arg("samples"), pybind11::arg("back_ground"), pybind11::arg("expand"));
        cl.def("draw_frame", &easy3d::Viewer::draw_frame);
        cl.def_static("poll_events", &easy3d::Viewer::poll_events);
        cl.def("request_close", &easy3d::Viewer::request_close);
        cl.def("should_close", &easy3d::Viewer::should_close);
        cl.def("show", &easy3d::Viewer::show);
        cl.def("hide", &easy3d::Viewer::hide);
        cl.def("point_under_pixel", [](const easy3d::Viewer& self, int x, int y) {
            bool found = false;
            auto point = self.point_under_pixel(x, y, found);
            return pybind11::make_tuple(point, found);
        }, pybind11::arg("x"), pybind11::arg("y"));
        cl.def("pick", &easy3d::Viewer::pick, pybind11::arg("x"), pybind11::arg("y"));
        cl.def("device", [](const easy3d::Viewer& self) -> const easy3d::graphics::RenderDevice& {
            return self.device();
        }, pybind11::return_value_policy::reference_internal);
        cl.def("capture", pybind11::overload_cast<>(&easy3d::Viewer::capture, pybind11::const_));
        cl.def("capture", pybind11::overload_cast<unsigned>(&easy3d::Viewer::capture, pybind11::const_),
               pybind11::arg("samples"));
        cl.def("capture", pybind11::overload_cast<unsigned, easy3d::graphics::FrameReadback>(&easy3d::Viewer::capture, pybind11::const_),
               pybind11::arg("samples"), pybind11::arg("readback"));
        cl.def("set_overlays", &easy3d::Viewer::set_overlays, pybind11::arg("commands"), pybind11::arg("foreground") = false);
        cl.def("clipping_planes", [](const easy3d::Viewer& self) { return self.clipping_planes(); });
        cl.def("set_clipping_planes", &easy3d::Viewer::set_clipping_planes, pybind11::arg("planes"));
        cl.def("render_settings", [](const easy3d::Viewer& self) -> const easy3d::RenderSettings& {
            return self.render_settings();
        }, pybind11::return_value_policy::reference_internal);
        cl.def("set_render_settings", &easy3d::Viewer::set_render_settings, pybind11::arg("settings"));
        cl.def("point_resource", &easy3d::Viewer::point_resource, pybind11::arg("drawable"));
        cl.def("select_points", &easy3d::Viewer::select_points, pybind11::arg("request"));
		cl.def("set_usage", (void (easy3d::Viewer::*)(const std::string &, const std::string &)) &easy3d::Viewer::set_usage, "doc", pybind11::arg("manual") = "default", pybind11::arg("screen_hint") = "");
		cl.def("set_animation", (void (easy3d::Viewer::*)(bool)) &easy3d::Viewer::set_animation, "Enable/Disable animation.\n \n\n To have animation,  must be provided to specify how scene geometry is modified.\n\nC++: easy3d::Viewer::set_animation(bool) --> void", pybind11::arg("b"));
		cl.def("is_animating", (bool (easy3d::Viewer::*)() const) &easy3d::Viewer::is_animating, "Is animation currently being performed.\n\nC++: easy3d::Viewer::is_animating() const --> bool");
//		cl.def("assign", (class easy3d::Viewer & (easy3d::Viewer::*)(const class easy3d::Viewer &)) &easy3d::Viewer::operator=, "C++: easy3d::Viewer::operator=(const class easy3d::Viewer &) --> class easy3d::Viewer &", pybind11::return_value_policy::automatic, pybind11::arg(""));

        // Expose the shortcut binding functions
        cl.def("bind_shortcut", [](easy3d::Viewer &self, const std::function<bool(easy3d::Viewer *, easy3d::Model *)> &func,
                                   easy3d::Model *model, easy3d::Viewer::Key key, easy3d::Viewer::Modifier modifier) {
                   self.bind_shortcut(func, model, key, modifier);
               },
               pybind11::arg("func"),
               pybind11::arg("model"),
               pybind11::arg("key"),
               pybind11::arg("modifier") = easy3d::Viewer::MODIF_NONE);
        cl.def("bind_shortcut", [](easy3d::Viewer &self, const std::function<bool(easy3d::Viewer *)> &action,
                                   easy3d::Viewer::Key key, easy3d::Viewer::Modifier modifier) {
                   self.bind_shortcut(action, key, modifier);
               },
               pybind11::arg("action"),
               pybind11::arg("key"),
               pybind11::arg("modifier") = easy3d::Viewer::MODIF_NONE);

        // Expose the shortcut unbinding functions
        cl.def("unbind_shortcut", [](easy3d::Viewer &self, easy3d::Viewer::Key key,
                                     easy3d::Viewer::Modifier modifier) {
                   self.unbind_shortcut(key, modifier);
               },
               pybind11::arg("key"),
               pybind11::arg("modifier") = easy3d::Viewer::MODIF_NONE);
        cl.def("unbind_shortcut", [](easy3d::Viewer &self, easy3d::Model *model) {
                   self.unbind_shortcut(model);
               },
               pybind11::arg("model"));

    }
}
