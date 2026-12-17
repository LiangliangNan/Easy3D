/** \cond LICENSE
 * Copyright (C) 2015-present Liangliang Nan <liangliang.nan@gmail.com>
 * https://3d.bk.tudelft.nl/liangliang/
 *
 * This file is part of Easy3D. If it is useful in your research/work,
 * I would be grateful if you show your appreciation by citing it:
 * ------------------------------------------------------------------
 *      Liangliang Nan.
 *      Easy3D: a lightweight, easy-to-use, and efficient C++ library
 *      for processing and rendering 3D data.
 *      Journal of Open Source Software, 6(64), 3255, 2021.
 * ------------------------------------------------------------------
 *
 * Easy3D is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License Version 3
 * as published by the Free Software Foundation.
 *
 * Easy3D is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 \endcond */

// The Linux implementation of the dialogs declared in dialogs.h: GTK when the build found it, and
// otherwise the desktop's helper programs (zenity, matedialog, qarma or kdialog), the way
// portable-file-dialogs did.

#include <easy3d/util/dialogs.h>
#include <easy3d/util/dialogs/dialogs_common.h>
#include <easy3d/util/file_system.h>

#if defined(EASY3D_WITH_GTK)

#include <gtk/gtk.h>
#include <gio/gio.h>
#if defined(GDK_WINDOWING_X11)
#include <gdk/gdkx.h>
#endif
#if defined(EASY3D_WITH_WAYLAND) && defined(GDK_WINDOWING_WAYLAND)
#include <gdk/gdkwayland.h>
#include <wayland-client.h>
#endif

#include <cstdint>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>


namespace easy3d {

    namespace dialog {

        namespace {

#if defined(EASY3D_WITH_WAYLAND) && defined(GDK_WINDOWING_WAYLAND)
            // The xdg-foreign protocol (unstable version 1, from xdg-foreign-unstable-v1.xml).
            // Only the part that exports a parent surface is needed: GDK imports the exported
            // handle itself in gdk_wayland_window_set_transient_for_exported().
            const struct wl_interface *easy3d_xdg_exported_types[] = { nullptr };
            const struct wl_message easy3d_zxdg_exported_requests[] = {
                { "destroy", "", easy3d_xdg_exported_types },
            };
            const struct wl_message easy3d_zxdg_exported_events[] = {
                { "handle", "s", easy3d_xdg_exported_types },
            };
            const struct wl_interface easy3d_zxdg_exported_interface = {
                "zxdg_exported_v1", 1,
                1, easy3d_zxdg_exported_requests,
                1, easy3d_zxdg_exported_events,
            };
            const struct wl_interface *easy3d_xdg_exporter_types[] = {
                nullptr,
                &easy3d_zxdg_exported_interface,
                &wl_surface_interface,
            };
            const struct wl_message easy3d_zxdg_exporter_requests[] = {
                { "destroy", "", easy3d_xdg_exporter_types },
                { "export", "no", easy3d_xdg_exporter_types + 1 },
            };
            const struct wl_interface easy3d_zxdg_exporter_interface = {
                "zxdg_exporter_v1", 1,
                2, easy3d_zxdg_exporter_requests,
                0, nullptr,
            };

            struct exporter_binding {
                struct wl_proxy *exporter;
            };

            void registry_global(void *data, struct wl_registry *registry, uint32_t name,
                                 const char *interface, uint32_t) {
                exporter_binding *binding = static_cast<exporter_binding *>(data);
                if (binding->exporter || !interface ||
                    std::strcmp(interface, "zxdg_exporter_v1") != 0)
                    return;
                binding->exporter = static_cast<struct wl_proxy *>(
                        wl_registry_bind(registry, name, &easy3d_zxdg_exporter_interface, 1));
            }

            void registry_global_remove(void *, struct wl_registry *, uint32_t) {}

            const struct wl_registry_listener registry_listener = {
                registry_global, registry_global_remove
            };

            struct wl_proxy *bind_exporter(struct wl_display *display) {
                if (!display)
                    return nullptr;
                struct wl_registry *registry = wl_display_get_registry(display);
                if (!registry)
                    return nullptr;
                exporter_binding binding = { nullptr };
                wl_registry_add_listener(registry, &registry_listener, &binding);
                if (wl_display_roundtrip(display) < 0) {
                    wl_registry_destroy(registry);
                    if (binding.exporter)
                        wl_proxy_destroy(binding.exporter);
                    return nullptr;
                }
                wl_registry_destroy(registry);
                return binding.exporter;
            }

            struct exported_listener {
                void (*handle)(void *data, struct wl_proxy *exported, const char *handle);
            };

            void exported_handle(void *data, struct wl_proxy *, const char *handle) {
                gdk_wayland_window_set_transient_for_exported(
                        static_cast<GdkWindow *>(data), const_cast<char *>(handle));
            }

            exported_listener easy3d_exported_listener = { exported_handle };

            struct wl_proxy *export_surface(struct wl_proxy *exporter, struct wl_surface *surface) {
                return wl_proxy_marshal_flags(exporter, 1, &easy3d_zxdg_exported_interface,
                        wl_proxy_get_version(exporter), 0, nullptr, surface);
            }
#endif

            // The parent of a dialog: the handle is connected to the dialog when GTK realizes it
            // (creates its window), because a transient relation needs the dialog window.
            struct parent_context {
                WindowHandle parent;
                GdkWindow *foreign_parent = nullptr;
#if defined(EASY3D_WITH_WAYLAND) && defined(GDK_WINDOWING_WAYLAND)
                struct wl_proxy *exporter = nullptr;
                struct wl_proxy *exported = nullptr;
#endif
            };

            bool backend_available(WindowSystem system) {
                (void)system;
#if defined(GDK_WINDOWING_X11)
                if (system == WindowSystem::x11)
                    return true;
#endif
#if defined(EASY3D_WITH_WAYLAND) && defined(GDK_WINDOWING_WAYLAND)
                if (system == WindowSystem::wayland)
                    return true;
#endif
                return false;
            }

            bool is_backend(GdkDisplay *display, WindowSystem system) {
                (void)display;
                (void)system;
#if defined(GDK_WINDOWING_X11)
                if (system == WindowSystem::x11)
                    return GDK_IS_X11_DISPLAY(display);
#endif
#if defined(EASY3D_WITH_WAYLAND) && defined(GDK_WINDOWING_WAYLAND)
                if (system == WindowSystem::wayland)
                    return GDK_IS_WAYLAND_DISPLAY(display);
#endif
                return false;
            }

            // A GDK screen that uses the parent's display server, opening a display for that
            // backend if the program has no GDK display on it yet.
            GdkScreen *screen_for(WindowSystem system) {
                GdkDisplayManager *manager = gdk_display_manager_get();
                if (!manager)
                    return nullptr;
                GdkDisplay *match = nullptr;
                GSList *displays = gdk_display_manager_list_displays(manager);
                for (GSList *item = displays; item && !match; item = item->next) {
                    GdkDisplay *display = GDK_DISPLAY(item->data);
                    if (is_backend(display, system))
                        match = display;
                }
                g_slist_free(displays);
                if (!match) {
                    const char *backend = system == WindowSystem::x11 ? "x11" : "wayland";
                    gdk_set_allowed_backends(backend);
                    GdkDisplay *opened = gdk_display_manager_open_display(manager, nullptr);
                    gdk_set_allowed_backends(nullptr);
                    if (opened) {
                        if (is_backend(opened, system))
                            match = opened;
                        else
                            gdk_display_close(opened);
                    }
                }
                return match ? gdk_display_get_default_screen(match) : nullptr;
            }

            void set_parent_on_realize(GtkWidget *dialog, gpointer data) {
                parent_context *context = static_cast<parent_context *>(data);
                GdkWindow *window = gtk_widget_get_window(dialog);
                if (!window)
                    return;
                if (context->parent.system == WindowSystem::x11) {
#if defined(GDK_WINDOWING_X11)
                    GdkDisplay *display = gtk_widget_get_display(dialog);
                    if (!display || !GDK_IS_X11_DISPLAY(display))
                        return;
                    const Window xid = static_cast<Window>(
                            reinterpret_cast<uintptr_t>(context->parent.handle));
                    GdkWindow *parent = gdk_x11_window_foreign_new_for_display(display, xid);
                    if (parent) {
                        gdk_window_set_transient_for(window, parent);
                        context->foreign_parent = parent;
                    }
#endif
                } else if (context->parent.system == WindowSystem::wayland) {
#if defined(EASY3D_WITH_WAYLAND) && defined(GDK_WINDOWING_WAYLAND)
                    GdkDisplay *gdk_display = gtk_widget_get_display(dialog);
                    if (!gdk_display || !GDK_IS_WAYLAND_DISPLAY(gdk_display))
                        return;
                    struct wl_display *display = context->parent.display
                            ? static_cast<struct wl_display *>(context->parent.display)
                            : gdk_wayland_display_get_wl_display(gdk_display);
                    struct wl_proxy *exporter = bind_exporter(display);
                    if (!exporter)
                        return;
                    context->exporter = exporter;
                    struct wl_proxy *exported = export_surface(
                            exporter, static_cast<struct wl_surface *>(context->parent.handle));
                    if (!exported)
                        return;
                    context->exported = exported;
                    wl_proxy_add_listener(exported, (void (**)(void)) &easy3d_exported_listener,
                                          window);
                    wl_display_roundtrip(display);
#endif
                }
            }

            void free_parent_context(gpointer data, GClosure *) {
                parent_context *context = static_cast<parent_context *>(data);
                if (context->foreign_parent)
                    g_object_unref(context->foreign_parent);
#if defined(EASY3D_WITH_WAYLAND) && defined(GDK_WINDOWING_WAYLAND)
                if (context->exported)
                    wl_proxy_marshal_flags(context->exported, 0, nullptr,
                            wl_proxy_get_version(context->exported), WL_MARSHAL_FLAG_DESTROY);
                if (context->exporter)
                    wl_proxy_marshal_flags(context->exporter, 0, nullptr,
                            wl_proxy_get_version(context->exporter), WL_MARSHAL_FLAG_DESTROY);
#endif
                delete context;
            }

            // Gives the dialog its parent window when an explicit X11 or Wayland handle was given.
            void set_parent(GtkWidget *dialog, const WindowHandle &parent) {
                if (!parent.handle || !backend_available(parent.system))
                    return;
                GdkScreen *screen = screen_for(parent.system);
                if (!screen)
                    return;
                gtk_window_set_screen(GTK_WINDOW(dialog), screen);
                parent_context *context = new parent_context;
                context->parent = parent;
                g_signal_connect_data(G_OBJECT(dialog), "realize", G_CALLBACK(set_parent_on_realize),
                                      context, free_parent_context, static_cast<GConnectFlags>(0));
            }

            // GTK can be initialised by a program that does not use it as its own toolkit: the
            // dialogs then have their own connection to the display.
            bool ensure_gtk() {
                static const bool ready = gtk_init_check(nullptr, nullptr) != FALSE;
                return ready;
            }

            // Leftover GTK work (hiding a closed dialog) is done before returning to the caller's
            // own event loop.
            void flush_events() {
                while (gtk_events_pending())
                    gtk_main_iteration();
            }

            std::string parent_of(const std::string &path) {
                const std::string::size_type slash = path.find_last_of('/');
                return slash == std::string::npos ? std::string() : path.substr(0, slash);
            }

            std::string file_name_of(const std::string &path) {
                const std::string::size_type slash = path.find_last_of('/');
                return slash == std::string::npos ? path : path.substr(slash + 1);
            }

            // GTK matches filter patterns case-sensitively. Latin letters become character
            // classes (a -> [Aa]), as nativefiledialog-extended does.
            std::string case_insensitive_glob(const std::string &pattern) {
                std::string result;
                result.reserve(pattern.size() * 4);
                for (char c : pattern) {
                    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
                        result += '[';
                        result += c;
                        result += char(c ^ 0x20);
                        result += ']';
                    } else {
                        result += c;
                    }
                }
                return result;
            }

            // The extension of the first real pattern in a filter, e.g. "obj" for
            // "*.obj *.ply". Empty when the patterns name no extension.
            std::string first_extension(const std::string &patterns_text) {
                std::istringstream patterns(patterns_text);
                std::string pattern;
                while (patterns >> pattern) {
                    if (pattern.compare(0, 2, "*.") != 0)
                        continue;
                    const std::string ext = pattern.substr(2);
                    if (ext.empty() || ext.find_first_of("*?[]/\\,") != std::string::npos)
                        continue;
                    return ext;
                }
                return std::string();
            }

            // The filters as GTK filters: a named filter accepting its globs. GTK keeps no
            // filter active (shown as "(None)") until one is selected, so select the first.
            void set_filters(GtkFileChooser *chooser, const std::vector<std::string> &filters) {
                GtkFileFilter *first = nullptr;
                for (const detail::filter_pair &pair : detail::filter_pairs(filters)) {
                    GtkFileFilter *filter = gtk_file_filter_new();
                    gtk_file_filter_set_name(filter, pair.label.c_str());
                    std::istringstream patterns(pair.patterns);
                    std::string pattern;
                    while (patterns >> pattern) {
                        if (pattern == "*.*")
                            pattern = "*";
                        gtk_file_filter_add_pattern(filter, case_insensitive_glob(pattern).c_str());
                    }
                    const std::string ext = first_extension(pair.patterns);
                    if (!ext.empty())
                        g_object_set_data_full(G_OBJECT(filter), "easy3d-save-extension",
                                               g_strdup(ext.c_str()), g_free);
                    gtk_file_chooser_add_filter(chooser, filter);
                    if (!first)
                        first = filter;
                }
                if (first)
                    gtk_file_chooser_set_filter(chooser, first);
            }

            // Gives the dialog the keyboard focus before it runs, as nativefiledialog-extended
            // does on X11 and Wayland.
            gint run_dialog(GtkWidget *dialog) {
                gtk_widget_show_all(dialog);
#if defined(GDK_WINDOWING_X11)
                GdkWindow *window = gtk_widget_get_window(dialog);
                if (window && GDK_IS_X11_DISPLAY(gtk_widget_get_display(dialog))) {
                    gdk_window_set_events(window, static_cast<GdkEventMask>(
                            gdk_window_get_events(window) | GDK_PROPERTY_CHANGE_MASK));
                    gtk_window_present_with_time(GTK_WINDOW(dialog), gdk_x11_get_server_time(window));
                } else
#endif
                {
                    gtk_window_present(GTK_WINDOW(dialog));
                }
                return gtk_dialog_run(GTK_DIALOG(dialog));
            }

            // Adds the extension of the selected filter when the typed save name has no dot.
            void append_save_extension(GtkButton *, gpointer data) {
                GtkFileChooser *chooser = GTK_FILE_CHOOSER(data);
                gchar *current = gtk_file_chooser_get_current_name(chooser);
                if (!current)
                    return;
                const std::string name(current);
                g_free(current);
                if (name.empty() || name.find('.') != std::string::npos)
                    return;
                GtkFileFilter *filter = gtk_file_chooser_get_filter(chooser);
                if (!filter)
                    return;
                const char *ext = static_cast<const char *>(
                        g_object_get_data(G_OBJECT(filter), "easy3d-save-extension"));
                if (!ext || !*ext)
                    return;
                gtk_file_chooser_set_current_name(chooser, (name + "." + ext).c_str());
            }

            void set_folder(GtkFileChooser *chooser, const std::string &directory) {
                if (!directory.empty() && file_system::is_directory(directory))
                    gtk_file_chooser_set_current_folder(chooser, directory.c_str());
            }

            GtkWidget *chooser_dialog(const std::string &title, GtkFileChooserAction action) {
                const char *accept = action == GTK_FILE_CHOOSER_ACTION_SAVE ? "_Save"
                                   : action == GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER ? "_Select" : "_Open";
                GtkWidget *dialog = gtk_file_chooser_dialog_new(
                        title.c_str(), nullptr, action,
                        "_Cancel", GTK_RESPONSE_CANCEL,
                        accept, GTK_RESPONSE_ACCEPT,
                        nullptr);
                gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
                return dialog;
            }

            std::string chosen_file(GtkFileChooser *chooser) {
                std::string path;
                gchar *chosen = gtk_file_chooser_get_filename(chooser);
                if (chosen) {
                    path = chosen;
                    g_free(chosen);
                }
                return path;
            }

            GtkMessageType message_type(Type type) {
                switch (type) {
                    case Type::warning:
                        return GTK_MESSAGE_WARNING;
                    case Type::error:
                        return GTK_MESSAGE_ERROR;
                    case Type::question:
                        return GTK_MESSAGE_QUESTION;
                    default:
                        return GTK_MESSAGE_INFO;
                }
            }

        } // namespace


        namespace {

            int alert(
                    const std::string &title,
                    const std::string &message,
                    Type type,
                    const std::vector<std::string> &buttons,
                    const WindowHandle &parent) {
                if (!ensure_gtk())
                    return -1;

                GtkWidget *dialog = gtk_message_dialog_new(
                        nullptr, GTK_DIALOG_MODAL, message_type(type), GTK_BUTTONS_NONE,
                        "%s", message.c_str());
                gtk_window_set_title(GTK_WINDOW(dialog), title.c_str());
                set_parent(dialog, parent);

                for (std::size_t i = 0; i < buttons.size(); ++i)
                    gtk_dialog_add_button(GTK_DIALOG(dialog), buttons[i].c_str(), int(100 + i));
                gtk_dialog_set_default_response(GTK_DIALOG(dialog), 100);

                const gint pressed = run_dialog(dialog);
                gtk_widget_destroy(dialog);
                flush_events();

                if (pressed >= 100 && pressed < 100 + int(buttons.size()))
                    return int(pressed) - 100;
                return -1;
            }

        } // namespace


        std::vector<std::string> open(
                const std::string &title,
                const std::string &default_dir,
                const std::vector<std::string> &filters,
                bool multiple) {
            std::vector<std::string> files;
            if (!ensure_gtk())
                return files;
            const WindowHandle parent = active_window();

            GtkWidget *dialog = chooser_dialog(title, GTK_FILE_CHOOSER_ACTION_OPEN);
            GtkFileChooser *chooser = GTK_FILE_CHOOSER(dialog);
            set_parent(dialog, parent);
            gtk_file_chooser_set_select_multiple(chooser, multiple ? TRUE : FALSE);
            set_filters(chooser, filters);
            set_folder(chooser, default_dir);

            if (run_dialog(dialog) == GTK_RESPONSE_ACCEPT) {
                GSList *names = gtk_file_chooser_get_filenames(chooser);
                for (GSList *item = names; item; item = item->next) {
                    files.emplace_back(static_cast<const char *>(item->data));
                    g_free(item->data);
                }
                g_slist_free(names);
            }
            gtk_widget_destroy(dialog);
            flush_events();
            return files;
        }


        std::string save(
                const std::string &title,
                const std::string &default_file_name,
                const std::vector<std::string> &filters,
                bool confirm_overwrite) {
            if (!ensure_gtk())
                return std::string();
            const WindowHandle parent = active_window();

            GtkWidget *dialog = chooser_dialog(title, GTK_FILE_CHOOSER_ACTION_SAVE);
            GtkFileChooser *chooser = GTK_FILE_CHOOSER(dialog);
            set_parent(dialog, parent);
            gtk_file_chooser_set_do_overwrite_confirmation(chooser, confirm_overwrite ? TRUE : FALSE);
            set_filters(chooser, filters);
            set_folder(chooser, parent_of(default_file_name));
            const std::string name = file_name_of(default_file_name);
            if (!name.empty())
                gtk_file_chooser_set_current_name(chooser, name.c_str());

            GtkWidget *accept = gtk_dialog_get_widget_for_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
            if (accept)
                g_signal_connect(G_OBJECT(accept), "pressed", G_CALLBACK(append_save_extension), chooser);

            std::string path;
            if (run_dialog(dialog) == GTK_RESPONSE_ACCEPT)
                path = chosen_file(chooser);
            gtk_widget_destroy(dialog);
            flush_events();
            return path;
        }


        std::string open_folder(
                const std::string &title,
                const std::string &default_dir) {
            if (!ensure_gtk())
                return std::string();
            const WindowHandle parent = active_window();

            GtkWidget *dialog = chooser_dialog(title, GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER);
            GtkFileChooser *chooser = GTK_FILE_CHOOSER(dialog);
            set_parent(dialog, parent);
            set_folder(chooser, default_dir);

            std::string path;
            if (run_dialog(dialog) == GTK_RESPONSE_ACCEPT)
                path = chosen_file(chooser);
            gtk_widget_destroy(dialog);
            flush_events();
            return path;
        }


        void notify(const std::string &title, const std::string &message, Type type) {
            GError *error = nullptr;
            GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
            if (!bus) {
                if (error)
                    g_error_free(error);
                return;
            }

            const char *icon = "dialog-information";
            if (type == Type::warning)
                icon = "dialog-warning";
            else if (type == Type::error)
                icon = "dialog-error";

            GVariantBuilder actions;
            g_variant_builder_init(&actions, G_VARIANT_TYPE("as"));
            GVariantBuilder hints;
            g_variant_builder_init(&hints, G_VARIANT_TYPE("a{sv}"));

            // Notify(app_name, replaces_id, app_icon, summary, body, actions, hints, timeout)
            GVariant *parameters = g_variant_new("(susssasa{sv}i)",
                                                 "Easy3D", guint32(0), icon,
                                                 title.c_str(), message.c_str(),
                                                 &actions, &hints, -1);
            GVariant *reply = g_dbus_connection_call_sync(
                    bus,
                    "org.freedesktop.Notifications",
                    "/org/freedesktop/Notifications",
                    "org.freedesktop.Notifications",
                    "Notify",
                    parameters,
                    nullptr,
                    G_DBUS_CALL_FLAGS_NONE,
                    -1,
                    nullptr,
                    &error);

            if (reply)
                g_variant_unref(reply);
            else if (error)
                g_error_free(error);
            g_object_unref(bus);
        }


        std::string open(
                const std::string &title,
                const std::string &default_dir,
                const std::vector<std::string> &filters) {
            const std::vector<std::string> files = open(title, default_dir, filters, false);
            return files.empty() ? std::string() : files.front();
        }


        Response message(
                const std::string &title,
                const std::string &message,
                Choice choice,
                Type type) {
            const WindowHandle parent = active_window();
            const int count = detail::button_count(choice);
            std::vector<std::string> buttons;
            buttons.reserve(count);
            for (int i = 0; i < count; ++i)
                buttons.push_back(detail::button_label(choice, i));

            const int pressed = alert(title, message, type, buttons, parent);
            if (pressed >= 0 && pressed < count)
                return detail::response_of(choice, pressed);
            return Response::cancel;
        }


        WindowHandle active_window() {
            if (!ensure_gtk())
                return WindowHandle();
            GdkDisplay *display = gdk_display_get_default();
            if (!display)
                return WindowHandle();
#if defined(GDK_WINDOWING_X11)
            if (GDK_IS_X11_DISPLAY(display)) {
                GdkScreen *screen = gdk_display_get_default_screen(display);
                GdkWindow *root = screen ? gdk_screen_get_root_window(screen) : nullptr;
                if (root) {
                    GdkAtom actual_type = 0;
                    gint actual_format = 0;
                    gint actual_length = 0;
                    guchar *data = nullptr;
                    if (gdk_property_get(root,
                            gdk_atom_intern_static_string("_NET_ACTIVE_WINDOW"),
                            gdk_atom_intern_static_string("WINDOW"),
                            0, sizeof(unsigned long), FALSE,
                            &actual_type, &actual_format, &actual_length, &data)) {
                        unsigned long xid = 0;
                        if (actual_format == 32 && actual_length > 0 && data) {
                            const std::size_t size = static_cast<std::size_t>(actual_length)
                                    < sizeof(xid) ? static_cast<std::size_t>(actual_length) : sizeof(xid);
                            std::memcpy(&xid, data, size);
                        }
                        if (data)
                            g_free(data);
                        if (xid)
                            return WindowHandle(WindowSystem::x11,
                                    reinterpret_cast<void *>(static_cast<uintptr_t>(xid)));
                    }
                }
            }
#endif
            return WindowHandle();
        }


    } // namespace dialog

} // namespace easy3d

#else // EASY3D_WITH_GTK

// Without GTK the dialogs are drawn by one of the desktop's helper programs, as
// portable-file-dialogs did it: zenity (or its forks matedialog and qarma) and kdialog.

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

#include <X11/Xatom.h>
#include <X11/Xlib.h>


namespace easy3d {

    namespace dialog {

        namespace {

            bool program_exists(const std::string &name) {
                const char *path = std::getenv("PATH");
                const std::string directories = path ? path : "/usr/local/bin:/usr/bin:/bin";
                std::string::size_type start = 0;
                while (start <= directories.size()) {
                    const std::string::size_type end = directories.find(':', start);
                    const std::string directory = directories.substr(
                            start, end == std::string::npos ? std::string::npos : end - start);
                    const std::string candidate =
                            (directory.empty() ? std::string(".") : directory) + "/" + name;
                    if (access(candidate.c_str(), X_OK) == 0)
                        return true;
                    if (end == std::string::npos)
                        break;
                    start = end + 1;
                }
                return false;
            }

            struct helper_program {
                std::string executable;
                bool kdialog_style; // kdialog's options differ from the zenity family's
            };

            // Chosen the way portable-file-dialogs chose it: kdialog on KDE when it is installed,
            // otherwise the first of zenity, matedialog and qarma.
            const helper_program &desktop_helper() {
                static const helper_program helper = []() -> helper_program {
                    const char *desktop = std::getenv("XDG_SESSION_DESKTOP");
                    const bool kde = desktop && std::string(desktop) == "KDE";
                    if (kde && program_exists("kdialog"))
                        return helper_program{"kdialog", true};
                    if (program_exists("zenity"))
                        return helper_program{"zenity", false};
                    if (program_exists("matedialog"))
                        return helper_program{"matedialog", false};
                    if (program_exists("qarma"))
                        return helper_program{"qarma", false};
                    if (program_exists("kdialog"))
                        return helper_program{"kdialog", true};
                    return helper_program{std::string(), false};
                }();
                return helper;
            }

            // A helper takes its arguments on a command line, so they are quoted before the line is
            // handed to the shell.
            std::string command_line(const std::vector<std::string> &command) {
                std::string line;
                for (std::size_t i = 0; i < command.size(); ++i) {
                    if (i > 0)
                        line += ' ';
                    line += '\'';
                    for (char c : command[i]) {
                        if (c == '\'')
                            line += "'\\''";
                        else
                            line += c;
                    }
                    line += '\'';
                }
                return line;
            }

            // The dialogs use Xlib to give the helper's window a parent. The library is loaded
            // at run time, so that this static library does not have to be linked against X11.
            struct x11_api {
                void *library = nullptr;
                Display *(*open_display)(const char *) = nullptr;
                int (*close_display)(Display *) = nullptr;
                Atom (*intern_atom)(Display *, const char *, Bool) = nullptr;
                int (*get_window_property)(Display *, Window, Atom, long, long, Bool, Atom,
                                           Atom *, int *, unsigned long *, unsigned long *,
                                           unsigned char **) = nullptr;
                int (*free_memory)(void *) = nullptr;
                int (*query_tree)(Display *, Window, Window *, Window *, Window **,
                                  unsigned int *) = nullptr;
                int (*get_window_attributes)(Display *, Window, XWindowAttributes *) = nullptr;
                int (*fetch_name)(Display *, Window, char **) = nullptr;
                int (*get_input_focus)(Display *, Window *, int *) = nullptr;
                int (*set_transient_for_hint)(Display *, Window, Window) = nullptr;
                int (*raise_window)(Display *, Window) = nullptr;
                int (*send_event)(Display *, Window, Bool, long, XEvent *) = nullptr;
                int (*flush)(Display *) = nullptr;

                x11_api() {
                    library = dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
                    if (!library)
                        library = dlopen("libX11.so", RTLD_LAZY | RTLD_LOCAL);
                    if (!library)
                        return;
                    load("XOpenDisplay", open_display);
                    load("XCloseDisplay", close_display);
                    load("XInternAtom", intern_atom);
                    load("XGetWindowProperty", get_window_property);
                    load("XFree", free_memory);
                    load("XQueryTree", query_tree);
                    load("XGetWindowAttributes", get_window_attributes);
                    load("XFetchName", fetch_name);
                    load("XGetInputFocus", get_input_focus);
                    load("XSetTransientForHint", set_transient_for_hint);
                    load("XRaiseWindow", raise_window);
                    load("XSendEvent", send_event);
                    load("XFlush", flush);
                    if (!open_display || !close_display || !intern_atom || !get_window_property ||
                        !free_memory || !query_tree || !get_window_attributes || !fetch_name ||
                        !get_input_focus || !set_transient_for_hint || !raise_window ||
                        !send_event || !flush) {
                        dlclose(library);
                        library = nullptr;
                    }
                }

                ~x11_api() {
                    if (library)
                        dlclose(library);
                }

                static const x11_api &instance() {
                    static const x11_api api;
                    return api;
                }

                bool valid() const { return library != nullptr; }

            private:
                template <typename Function>
                void load(const char *name, Function &function) {
                    function = reinterpret_cast<Function>(dlsym(library, name));
                }
            };

            // Gives the helper's dialog window the active application window as its parent, so
            // that the window manager keeps the dialog above its parent window and blocks input
            // to it, as for a dialog that belongs to the application itself.
            class parent_hint {
            public:
                explicit parent_hint(const WindowHandle &parent)
                        : x11_(x11_api::instance()), display_(nullptr), root_(None), active_(None),
                          owns_display_(false) {
                    if (!x11_.valid())
                        return;
                    const bool explicit_x11 = parent.system == WindowSystem::x11 && parent.handle;
                    if (explicit_x11 && parent.display) {
                        display_ = static_cast<Display *>(parent.display);
                    } else {
                        display_ = x11_.open_display(nullptr);
                        owns_display_ = display_ != nullptr;
                    }
                    if (display_) {
                        root_ = DefaultRootWindow(display_);
                        active_ = explicit_x11
                                ? static_cast<Window>(reinterpret_cast<uintptr_t>(parent.handle))
                                : active_window();
                    }
                }

                ~parent_hint() {
                    if (display_ && owns_display_)
                        x11_.close_display(display_);
                }

                // Returns true when the dialog window was found (or when no hint can be set).
                bool attach(pid_t pid, const std::string &title) {
                    if (!display_ || root_ == None)
                        return true;
                    if (active_ == None)
                        active_ = active_window();
                    if (active_ == None)
                        return true;

                    std::vector<Window> windows;
                    collect_windows(root_, windows);
                    Window by_title = None;
                    Window by_pid = None;
                    for (Window window : windows) {
                        if (!is_viewable(window))
                            continue;
                        const bool title_matches = !title.empty() && window_title(window) == title;
                        const bool pid_matches = window_pid(window) == static_cast<unsigned long>(pid);
                        if (title_matches && pid_matches) {
                            attach_window(window);
                            return true;
                        }
                        if (title_matches && by_title == None)
                            by_title = window;
                        if (pid_matches && by_pid == None)
                            by_pid = window;
                    }
                    const Window window = by_title != None ? by_title : by_pid;
                    if (window == None)
                        return false;
                    attach_window(window);
                    return true;
                }

                // Returns focus and stacking to the parent after the helper closes.
                void restore_parent() const {
                    if (!display_ || active_ == None)
                        return;
                    activate(active_);
                }

            private:
                void collect_windows(Window parent, std::vector<Window> &windows) const {
                    Window root_return = None, parent_return = None;
                    Window *children = nullptr;
                    unsigned int count = 0;
                    if (!x11_.query_tree(display_, parent, &root_return, &parent_return, &children, &count))
                        return;
                    for (unsigned int i = 0; i < count; ++i) {
                        windows.push_back(children[i]);
                        collect_windows(children[i], windows);
                    }
                    if (children)
                        x11_.free_memory(children);
                }

                bool is_viewable(Window window) const {
                    XWindowAttributes attributes;
                    if (!x11_.get_window_attributes(display_, window, &attributes))
                        return false;
                    return attributes.map_state == IsViewable && attributes.c_class == InputOutput;
                }

                unsigned long window_pid(Window window) const {
                    const Atom atom = x11_.intern_atom(display_, "_NET_WM_PID", True);
                    if (atom == None)
                        return 0;
                    Atom type = None;
                    int format = 0;
                    unsigned long count = 0, after = 0;
                    unsigned char *data = nullptr;
                    unsigned long value = 0;
                    if (x11_.get_window_property(display_, window, atom, 0, 1, False, XA_CARDINAL,
                                                 &type, &format, &count, &after, &data) == Success && data) {
                        if (format == 32 && count > 0)
                            value = *reinterpret_cast<unsigned long *>(data);
                        x11_.free_memory(data);
                    }
                    return value;
                }

                std::string window_title(Window window) const {
                    const Atom net_name = x11_.intern_atom(display_, "_NET_WM_NAME", True);
                    if (net_name != None) {
                        Atom type = None;
                        int format = 0;
                        unsigned long count = 0, after = 0;
                        unsigned char *data = nullptr;
                        if (x11_.get_window_property(display_, window, net_name, 0, 1024, False,
                                                     AnyPropertyType, &type, &format, &count,
                                                     &after, &data) == Success && data) {
                            std::string title;
                            if (format == 8 && count > 0)
                                title.assign(reinterpret_cast<const char *>(data), count);
                            x11_.free_memory(data);
                            if (!title.empty())
                                return title;
                        }
                    }
                    char *name = nullptr;
                    if (x11_.fetch_name(display_, window, &name) && name) {
                        const std::string title(name);
                        x11_.free_memory(name);
                        return title;
                    }
                    return std::string();
                }

                Window active_window() const {
                    const Atom atom = x11_.intern_atom(display_, "_NET_ACTIVE_WINDOW", True);
                    if (atom != None) {
                        Atom type = None;
                        int format = 0;
                        unsigned long count = 0, after = 0;
                        unsigned char *data = nullptr;
                        if (x11_.get_window_property(display_, root_, atom, 0, 1, False, XA_WINDOW,
                                                     &type, &format, &count, &after, &data) == Success && data) {
                            const Window window = *reinterpret_cast<unsigned long *>(data);
                            x11_.free_memory(data);
                            if (window != None)
                                return window;
                        }
                    }
                    Window focus = None;
                    int revert = 0;
                    x11_.get_input_focus(display_, &focus, &revert);
                    if (revert == RevertToPointerRoot || focus == PointerRoot || focus == None)
                        return None;
                    return top_level(focus);
                }

                Window top_level(Window window) const {
                    while (window != None) {
                        Window root_return = None, parent_return = None;
                        Window *children = nullptr;
                        unsigned int count = 0;
                        if (!x11_.query_tree(display_, window, &root_return, &parent_return, &children, &count))
                            return window;
                        if (children)
                            x11_.free_memory(children);
                        if (parent_return == root_ || parent_return == None)
                            return window;
                        window = parent_return;
                    }
                    return None;
                }

                void activate(Window window) const {
                    x11_.raise_window(display_, window);
                    const Atom net_active = x11_.intern_atom(display_, "_NET_ACTIVE_WINDOW", True);
                    if (net_active != None) {
                        XEvent event = {};
                        event.xclient.type = ClientMessage;
                        event.xclient.window = window;
                        event.xclient.message_type = net_active;
                        event.xclient.format = 32;
                        event.xclient.data.l[0] = 1; // an application
                        event.xclient.data.l[1] = CurrentTime;
                        event.xclient.data.l[2] = 0;
                        x11_.send_event(display_, root_, False,
                                        SubstructureRedirectMask | SubstructureNotifyMask, &event);
                    }
                    x11_.flush(display_);
                }

                void attach_window(Window window) {
                    if (window == active_)
                        return;
                    x11_.set_transient_for_hint(display_, window, active_);
                    activate(window);
                }

                const x11_api &x11_;
                Display *display_;
                Window root_;
                Window active_;
                bool owns_display_;
            };

            // Runs a helper directly (without a shell) and collects its standard output. Some
            // helpers initialize a toolkit of their own and complain about it, so their standard
            // error is dropped.
            int start_process(const std::vector<std::string> &command, int &read_fd) {
                read_fd = -1;
                int fds[2];
                if (pipe(fds) != 0)
                    return -1;
                const pid_t pid = fork();
                if (pid < 0) {
                    close(fds[0]);
                    close(fds[1]);
                    return -1;
                }
                if (pid == 0) {
                    close(fds[0]);
                    dup2(fds[1], STDOUT_FILENO);
                    close(fds[1]);
                    const int null_fd = ::open("/dev/null", O_WRONLY);
                    if (null_fd >= 0) {
                        dup2(null_fd, STDERR_FILENO);
                        close(null_fd);
                    }
                    std::vector<char *> argv;
                    argv.reserve(command.size() + 1);
                    for (const std::string &arg : command)
                        argv.push_back(const_cast<char *>(arg.c_str()));
                    argv.push_back(nullptr);
                    execvp(argv[0], argv.data());
                    _exit(127);
                }
                close(fds[1]);
                read_fd = fds[0];
                return pid;
            }

            // Runs a helper and collects its standard output. The exit code is -1 if the helper
            // could not be run at all.
            int run(const std::vector<std::string> &command, std::string &output,
                    const std::string &title, const WindowHandle &parent) {
                parent_hint hint(parent);
                int fd = -1;
                const pid_t pid = start_process(command, fd);
                if (pid < 0)
                    return -1;

                bool attached = false;
                int attempts = 0;
                char buffer[512];
                while (true) {
                    struct pollfd descriptor;
                    descriptor.fd = fd;
                    descriptor.events = POLLIN;
                    descriptor.revents = 0;
                    const int timeout = (attached || attempts >= 500) ? -1 : 20;
                    const int ready = poll(&descriptor, 1, timeout);
                    if (ready < 0) {
                        if (errno == EINTR)
                            continue;
                        break;
                    }
                    if (ready > 0 && (descriptor.revents & (POLLIN | POLLHUP | POLLERR))) {
                        const ssize_t count = read(fd, buffer, sizeof(buffer));
                        if (count > 0) {
                            output.append(buffer, static_cast<std::size_t>(count));
                            continue;
                        }
                        if (count == 0)
                            break;
                        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                            continue;
                        break;
                    }
                    if (!attached && attempts < 500) {
                        ++attempts;
                        attached = hint.attach(pid, title);
                    }
                }
                close(fd);
                int status = 0;
                pid_t waited = -1;
                do {
                    waited = waitpid(pid, &status, 0);
                } while (waited < 0 && errno == EINTR);
                hint.restore_parent();
                if (waited < 0 || !WIFEXITED(status))
                    return -1;
                return WEXITSTATUS(status);
            }

            // A notification goes away on its own, possibly after a while, so it is not waited for.
            void spawn(const std::vector<std::string> &command) {
                const int result = std::system((command_line(command) + " >/dev/null 2>&1 &").c_str());
                (void) result;
            }

            // A helper's output without the line endings and spaces around it.
            std::string trimmed(const std::string &text) {
                const std::string::size_type first = text.find_first_not_of(" \r\n");
                const std::string::size_type last = text.find_last_not_of(" \r\n");
                return first == std::string::npos ? std::string()
                                                  : text.substr(first, last - first + 1);
            }

            // The paths a helper printed, one per line.
            std::vector<std::string> selected_files(const std::string &output) {
                std::vector<std::string> files;
                std::string::size_type start = 0;
                while (start < output.size()) {
                    std::string::size_type end = output.find('\n', start);
                    if (end == std::string::npos)
                        end = output.size();
                    const std::string file = output.substr(start, end - start);
                    if (!file.empty())
                        files.push_back(file);
                    start = end + 1;
                }
                return files;
            }

            // One path, without the trailing slash some helpers add to a directory.
            std::string selected_path(const std::string &output) {
                std::string path = trimmed(output);
                if (path.size() > 1 && path.back() == '/')
                    path.pop_back();
                return path;
            }

            // zenity takes one "description|patterns" argument per filter, kdialog a single
            // "description(patterns) | description(patterns)" argument.
            void zenity_filters(std::vector<std::string> &command, const std::vector<std::string> &filters) {
                for (const detail::filter_pair &pair : detail::filter_pairs(filters)) {
                    command.push_back("--file-filter");
                    command.push_back(pair.label + "|" + pair.patterns);
                }
            }

            std::string kdialog_filters(const std::vector<std::string> &filters) {
                std::string result;
                for (const detail::filter_pair &pair : detail::filter_pairs(filters)) {
                    // kdialog shows the description and its patterns in one string, which a filter
                    // listing its patterns in parentheses already is.
                    const std::string filter = pair.label.find('(') == std::string::npos
                                               ? pair.label + " (" + pair.patterns + ")" : pair.label;
                    result += (result.empty() ? "" : " | ") + filter;
                }
                return result;
            }

            const char *icon_name(Type type) {
                switch (type) {
                    case Type::warning:
                        return "dialog-warning";
                    case Type::error:
                        return "dialog-error";
                    case Type::question:
                        return "dialog-question";
                    default:
                        return "dialog-information";
                }
            }

        } // namespace


        namespace {

            int alert(
                    const std::string &title,
                    const std::string &message,
                    Type type,
                    const std::vector<std::string> &buttons,
                    const WindowHandle &parent) {
                const helper_program &helper = desktop_helper();
                if (helper.executable.empty() || buttons.empty())
                    return -1;

                std::vector<std::string> command{helper.executable};
                if (helper.kdialog_style) {
                    // kdialog has no error message box with buttons, so an error is shown as a
                    // warning; its labels replace the Yes, No and Cancel ones.
                    if (buttons.size() == 1)
                        command.push_back(type == Type::error ? "--error"
                                            : type == Type::warning ? "--sorry" : "--msgbox");
                    else {
                        const std::string kind = type == Type::info || type == Type::question
                                                 ? "" : "warning";
                        command.push_back("--" + kind + (buttons.size() == 2 ? "yesno" : "yesnocancel"));
                        command.push_back("--yes-label");
                        command.push_back(buttons[0]);
                        command.push_back("--no-label");
                        command.push_back(buttons[1]);
                        if (buttons.size() > 2) {
                            command.push_back("--cancel-label");
                            command.push_back(buttons[2]);
                        }
                    }
                    command.push_back("--title");
                    command.push_back(title);
                    command.push_back(message);
                } else {
                    // zenity reports the OK button as 0 and both Cancel and an extra button as 1,
                    // the latter writing the label of the button to standard output.
                    if (buttons.size() == 1) {
                        command.push_back(type == Type::error ? "--error"
                                            : type == Type::warning ? "--warning" : "--info");
                    } else {
                        command.push_back("--question");
                        command.push_back("--ok-label");
                        command.push_back(buttons[0]);
                        command.push_back("--cancel-label");
                        command.push_back(buttons.back());
                        if (buttons.size() > 2)
                            command.push_back("--extra-button=" + buttons[1]);
                    }
                    command.push_back("--modal");
                    command.push_back("--title");
                    command.push_back(title);
                    command.push_back("--text");
                    command.push_back(message);
                    if (buttons.size() > 1)
                        command.push_back(std::string("--icon=") + icon_name(type));
                }

                std::string output;
                const int code = run(command, output, title, parent);
                if (code < 0)
                    return -1;
                if (buttons.size() == 1)
                    return code == 0 ? 0 : -1;

                if (helper.kdialog_style) {
                    // 0 for Yes, 1 for No and 2 for Cancel; an error exits with another code.
                    return code < int(buttons.size()) ? code : int(buttons.size()) - 1;
                }
                if (code == 0)
                    return 0;
                if (buttons.size() > 2 && trimmed(output) == buttons[1])
                    return 1;
                return int(buttons.size()) - 1;
            }

        } // namespace


        std::vector<std::string> open(
                const std::string &title,
                const std::string &default_dir,
                const std::vector<std::string> &filters,
                bool multiple) {
            std::vector<std::string> files;
            const WindowHandle parent = active_window();
            const helper_program &helper = desktop_helper();
            if (helper.executable.empty())
                return files;

            std::vector<std::string> command{helper.executable};
            if (helper.kdialog_style) {
                command.push_back("--getopenfilename");
                command.push_back(default_dir);
                command.push_back(kdialog_filters(filters));
                command.push_back("--title");
                command.push_back(title);
                if (multiple) {
                    command.push_back("--multiple");
                    command.push_back("--separate-output"); // otherwise one line, space separated
                }
            } else {
                command.push_back("--file-selection");
                command.push_back("--modal");
                command.push_back("--title");
                command.push_back(title);
                if (!default_dir.empty())
                    command.push_back("--filename=" + default_dir);
                zenity_filters(command, filters);
                if (multiple) {
                    command.push_back("--separator=\n");
                    command.push_back("--multiple");
                }
            }

            std::string output;
            if (run(command, output, title, parent) != 0) // a cancelled dialog exits with a non-zero code
                return files;
            return selected_files(output);
        }


        std::string save(
                const std::string &title,
                const std::string &default_file_name,
                const std::vector<std::string> &filters,
                bool confirm_overwrite) {
            // zenity's --confirm-overwrite is deprecated and does nothing, and kdialog's save
            // dialog asks by itself, so only the signature shared with the other platforms
            // carries the flag.
            (void) confirm_overwrite;
            const WindowHandle parent = active_window();

            const helper_program &helper = desktop_helper();
            if (helper.executable.empty())
                return std::string();

            std::vector<std::string> command{helper.executable};
            if (helper.kdialog_style) {
                command.push_back("--getsavefilename");
                command.push_back(default_file_name);
                command.push_back(kdialog_filters(filters));
                command.push_back("--title");
                command.push_back(title);
            } else {
                command.push_back("--file-selection");
                command.push_back("--save");
                command.push_back("--modal");
                command.push_back("--title");
                command.push_back(title);
                if (!default_file_name.empty())
                    command.push_back("--filename=" + default_file_name);
                zenity_filters(command, filters);
            }

            std::string output;
            if (run(command, output, title, parent) != 0)
                return std::string();
            return selected_path(output);
        }


        std::string open_folder(
                const std::string &title,
                const std::string &default_dir) {
            const WindowHandle parent = active_window();
            const helper_program &helper = desktop_helper();
            if (helper.executable.empty())
                return std::string();

            std::vector<std::string> command{helper.executable};
            if (helper.kdialog_style) {
                command.push_back("--getexistingdirectory");
                command.push_back(default_dir);
                command.push_back("--title");
                command.push_back(title);
            } else {
                command.push_back("--file-selection");
                command.push_back("--directory");
                command.push_back("--modal");
                command.push_back("--title");
                command.push_back(title);
                if (!default_dir.empty())
                    command.push_back("--filename=" + default_dir);
            }

            std::string output;
            if (run(command, output, title, parent) != 0)
                return std::string();
            return selected_path(output);
        }


        void notify(const std::string &title, const std::string &message, Type type) {
            const helper_program &helper = desktop_helper();
            if (helper.executable.empty())
                return;

            std::vector<std::string> command{helper.executable};
            if (helper.kdialog_style) {
                command.push_back("--icon"); // kdialog shows this icon in the popup
                command.push_back(icon_name(type));
                command.push_back("--title");
                command.push_back(title);
                command.push_back("--passivepopup");
                command.push_back(message);
                command.push_back("5");
            } else {
                command.push_back("--notification");
                command.push_back("--text");
                command.push_back(title + "\n" + message);
                command.push_back(std::string("--icon=") + icon_name(type));
            }
            spawn(command);
        }


        std::string open(
                const std::string &title,
                const std::string &default_dir,
                const std::vector<std::string> &filters) {
            const std::vector<std::string> files = open(title, default_dir, filters, false);
            return files.empty() ? std::string() : files.front();
        }


        Response message(
                const std::string &title,
                const std::string &message,
                Choice choice,
                Type type) {
            const WindowHandle parent = active_window();
            const int count = detail::button_count(choice);
            std::vector<std::string> buttons;
            buttons.reserve(count);
            for (int i = 0; i < count; ++i)
                buttons.push_back(detail::button_label(choice, i));

            const int pressed = alert(title, message, type, buttons, parent);
            if (pressed >= 0 && pressed < count)
                return detail::response_of(choice, pressed);
            return Response::cancel;
        }


        WindowHandle active_window() {
            const x11_api &api = x11_api::instance();
            if (!api.valid())
                return WindowHandle();
            Display *display = api.open_display(nullptr);
            if (!display)
                return WindowHandle();
            const Window root = DefaultRootWindow(display);
            const Atom atom = api.intern_atom(display, "_NET_ACTIVE_WINDOW", True);
            Window xid = None;
            if (atom != None) {
                Atom type = None;
                int format = 0;
                unsigned long count = 0, after = 0;
                unsigned char *data = nullptr;
                if (api.get_window_property(display, root, atom, 0, 1, False, XA_WINDOW,
                                            &type, &format, &count, &after, &data) == Success && data) {
                    if (format == 32 && count > 0)
                        xid = *reinterpret_cast<Window *>(data);
                    api.free_memory(data);
                }
            }
            api.close_display(display);
            if (xid != None)
                return WindowHandle(WindowSystem::x11,
                        reinterpret_cast<void *>(static_cast<uintptr_t>(xid)));
            return WindowHandle();
        }


    } // namespace dialog

} // namespace easy3d

#endif // EASY3D_WITH_GTK
