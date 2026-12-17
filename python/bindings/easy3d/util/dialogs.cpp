#include <easy3d/util/dialogs.h>

#include <memory>
#include <vector>

#include <pybind11/pybind11.h>
#include <pybind11/stl.h>


#ifndef BINDER_PYBIND11_TYPE_CASTER
	#define BINDER_PYBIND11_TYPE_CASTER
	PYBIND11_DECLARE_HOLDER_TYPE(T, std::shared_ptr<T>, false)
	PYBIND11_DECLARE_HOLDER_TYPE(T, T*, false)
	PYBIND11_MAKE_OPAQUE(std::shared_ptr<void>)
#endif


void bind_easy3d_util_dialog(pybind11::module_& m)
{
	// easy3d::dialog::open(const std::string &, const std::string &, const class std::vector<std::string> &, bool) file:easy3d/util/dialogs.h
	m.def("open", [](const std::string & title, const std::string & default_dir, const class std::vector<std::string> & filters, bool multiple) -> class std::vector<std::string> {
		return easy3d::dialog::open(title, default_dir, filters, multiple);
	}, "Open a native file open dialog.\n \n\n The title of the dialog, e.g., \"Please choose the file(s) to open\".\n \n\n The default directory, e.g., resource::directory() + \"/data/\".\n \n\n The accepted file filters. A filter lists the patterns it accepts in\n              parentheses, e.g.,\n              const std::vector<std::string> filters = {\n                  \"Mesh Files (*.obj *.ply)\",\n                  \"Point Cloud Files (*.bin *.xyz *.ply)\",\n                  \"All Files (*.*)\"\n              };\n \n\n Allow choosing multiple files when true.\n \n\n The chosen file names (empty if the dialog was cancelled).\n\nC++: easy3d::dialog::open(const std::string &, const std::string &, const class std::vector<std::string> &, bool) --> class std::vector<std::string>", pybind11::arg("title"), pybind11::arg("default_dir"), pybind11::arg("filters"), pybind11::arg("multiple"));

	// easy3d::dialog::open(const std::string &, const std::string &, const class std::vector<std::string> &) file:easy3d/util/dialogs.h
	m.def("open", []() -> std::string { return easy3d::dialog::open(); }, "");
	m.def("open", [](const std::string & title) -> std::string { return easy3d::dialog::open(title); }, "", pybind11::arg("title"));
	m.def("open", [](const std::string & title, const std::string & default_dir) -> std::string { return easy3d::dialog::open(title, default_dir); }, "", pybind11::arg("title"), pybind11::arg("default_dir"));
	m.def("open", [](const std::string & title, const std::string & default_dir, const class std::vector<std::string> & filters) -> std::string {
		return easy3d::dialog::open(title, default_dir, filters);
	}, "Open a native file open dialog.\n \n\n The title of the dialog, e.g., \"Please choose a file to open\".\n \n\n The default directory, e.g., resource::directory() + \"/data/\".\n \n\n The accepted file filters, each listing the patterns it accepts in\n                parentheses, e.g.,\n                      const std::vector<std::string> filters = {\n                          \"Mesh Files (*.obj *.ply)\",\n                          \"Point Cloud Files (*.bin *.xyz *.ply)\",\n                          \"All Files (*.*)\"\n                      };\n \n\n The selected file name (empty if no file was selected).\n\nC++: easy3d::dialog::open(const std::string &, const std::string &, const class std::vector<std::string> &) --> std::string", pybind11::arg("title"), pybind11::arg("default_dir"), pybind11::arg("filters"));

	// easy3d::dialog::save(const std::string &, const std::string &, const class std::vector<std::string> &, bool) file:easy3d/util/dialogs.h
	m.def("save", []() -> std::string { return easy3d::dialog::save(); }, "");
	m.def("save", [](const std::string & title) -> std::string { return easy3d::dialog::save(title); }, "", pybind11::arg("title"));
	m.def("save", [](const std::string & title, const std::string & default_file_name) -> std::string { return easy3d::dialog::save(title, default_file_name); }, "", pybind11::arg("title"), pybind11::arg("default_file_name"));
	m.def("save", [](const std::string & title, const std::string & default_file_name, const class std::vector<std::string> & filters) -> std::string { return easy3d::dialog::save(title, default_file_name, filters); }, "", pybind11::arg("title"), pybind11::arg("default_file_name"), pybind11::arg("filters"));
	m.def("save", [](const std::string & title, const std::string & default_file_name, const class std::vector<std::string> & filters, bool confirm_overwrite) -> std::string {
		return easy3d::dialog::save(title, default_file_name, filters, confirm_overwrite);
	}, "Open a native file save dialog.\n \n\n The title of the dialog, e.g., \"Please choose a file name\".\n \n\n The suggested file name, e.g., /project/data/bunny.ply\n \n\n The accepted file filters, each listing the patterns it accepts in\n              parentheses, e.g.,\n              const std::vector<std::string> filters = {\n                  \"Mesh Files (*.obj *.ply)\",\n                  \"Point Cloud Files (*.bin *.xyz *.ply)\",\n                  \"All Files (*.*)\"\n              };\n \n\n Ask before replacing a file of the same name. macOS always asks and\n                         the Linux dialogs ignore the flag, so only Windows can turn the question\n                         off.\n \n\n The chosen file name (empty if no file name was chosen).\n\nC++: easy3d::dialog::save(const std::string &, const std::string &, const class std::vector<std::string> &, bool) --> std::string", pybind11::arg("title"), pybind11::arg("default_file_name"), pybind11::arg("filters"), pybind11::arg("confirm_overwrite"));

	// easy3d::dialog::open_folder(const std::string &, const std::string &) file:easy3d/util/dialogs.h
	m.def("open_folder", []() -> std::string { return easy3d::dialog::open_folder(); }, "");
	m.def("open_folder", [](const std::string & title) -> std::string { return easy3d::dialog::open_folder(title); }, "", pybind11::arg("title"));
	m.def("open_folder", [](const std::string & title, const std::string & default_dir) -> std::string {
		return easy3d::dialog::open_folder(title, default_dir);
	}, "Open a folder dialog.\n \n\n The title of the dialog, e.g., \"Please choose a folder\".\n \n\n The suggested directory, e.g., /project/data/\n \n\n The chosen folder (empty if no folder was chosen).\n\nC++: easy3d::dialog::open_folder(const std::string &, const std::string &) --> std::string", pybind11::arg("title"), pybind11::arg("default_dir"));

	// easy3d::dialog::Type file:easy3d/util/dialogs.h
	pybind11::enum_<easy3d::dialog::Type>(m, "Type", "The kind of a message or a notification. See 'message' and 'notify'.")
		.value("info", easy3d::dialog::Type::info)
		.value("warning", easy3d::dialog::Type::warning)
		.value("error", easy3d::dialog::Type::error)
		.value("question", easy3d::dialog::Type::question);

	// easy3d::dialog::Response file:easy3d/util/dialogs.h
	pybind11::enum_<easy3d::dialog::Response>(m, "Response", "The button the user pressed in a message box.")
		.value("cancel", easy3d::dialog::Response::cancel)
		.value("ok", easy3d::dialog::Response::ok)
		.value("yes", easy3d::dialog::Response::yes)
		.value("no", easy3d::dialog::Response::no)
		.value("abort", easy3d::dialog::Response::abort)
		.value("retry", easy3d::dialog::Response::retry)
		.value("ignore", easy3d::dialog::Response::ignore);

	// easy3d::dialog::Choice file:easy3d/util/dialogs.h
	pybind11::enum_<easy3d::dialog::Choice>(m, "Choice", "The buttons a message box offers, the first of them being the default button.")
		.value("ok", easy3d::dialog::Choice::ok)
		.value("ok_cancel", easy3d::dialog::Choice::ok_cancel)
		.value("yes_no", easy3d::dialog::Choice::yes_no)
		.value("yes_no_cancel", easy3d::dialog::Choice::yes_no_cancel)
		.value("retry_cancel", easy3d::dialog::Choice::retry_cancel)
		.value("abort_retry_ignore", easy3d::dialog::Choice::abort_retry_ignore);

	// easy3d::dialog::notify(const std::string &, const std::string &, enum easy3d::dialog::Type) file:easy3d/util/dialogs.h
	m.def("notify", [](const std::string & title, const std::string & message) -> void { return easy3d::dialog::notify(title, message); }, "", pybind11::arg("title"), pybind11::arg("message"));
	m.def("notify", (void (*)(const std::string &, const std::string &, enum easy3d::dialog::Type)) &easy3d::dialog::notify, "Show a notification.\n \n\n The title of the notification dialog.\n \n\n The message string.\n \n\n The notification type. Default is 'info'. See 'Type'.\n\nC++: easy3d::dialog::notify(const std::string &, const std::string &, enum easy3d::dialog::Type) --> void", pybind11::arg("title"), pybind11::arg("message"), pybind11::arg("type"));

	// easy3d::dialog::message(const std::string &, const std::string &, enum easy3d::dialog::Choice, enum easy3d::dialog::Type) file:easy3d/util/dialogs.h
	m.def("message", [](const std::string & title, const std::string & message) -> easy3d::dialog::Response { return easy3d::dialog::message(title, message); }, "", pybind11::arg("title"), pybind11::arg("message"));
	m.def("message", [](const std::string & title, const std::string & message, enum easy3d::dialog::Choice const & choice) -> easy3d::dialog::Response { return easy3d::dialog::message(title, message, choice); }, "", pybind11::arg("title"), pybind11::arg("message"), pybind11::arg("choice"));
	m.def("message", [](const std::string & title, const std::string & message, enum easy3d::dialog::Choice choice, enum easy3d::dialog::Type type) -> easy3d::dialog::Response {
		return easy3d::dialog::message(title, message, choice, type);
	}, "Show a message box and wait for the user's response.\n \n\n The title of the message box.\n \n\n The message string.\n \n\n The options for the user. Default is 'ok_cancel'. See 'Choice'.\n \n\n The message type. Default is 'info'. See 'Type'.\n \n\n The user's response. See 'Response'.\n\nC++: easy3d::dialog::message(const std::string &, const std::string &, enum easy3d::dialog::Choice, enum easy3d::dialog::Type) --> enum easy3d::dialog::Response", pybind11::arg("title"), pybind11::arg("message"), pybind11::arg("choice"), pybind11::arg("type"));

}
