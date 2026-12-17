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

// The macOS implementation of the dialogs declared in dialogs.h: AppKit panels and alerts, which
// belong to this application and therefore take the keyboard focus when they appear. The build
// compiles this file as Objective-C++ (see easy3d/util/CMakeLists.txt).

#include <easy3d/util/dialogs.h>
#include <easy3d/util/dialogs/dialogs_common.h>
#include <easy3d/util/file_system.h>

#import <Cocoa/Cocoa.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include <sstream>


namespace easy3d {

    namespace dialog {

        namespace {

            NSString *ns(const std::string &s) {
                return [NSString stringWithUTF8String:s.c_str()];
            }

            // The application has to be active, or macOS shows the panel belonging to it without
            // keyboard focus and the click that activates the panel is swallowed.
            void activate() {
                if (@available(macOS 14.0, *)) {
                    [NSApp activate];
                    return;
                }

                // On macOS 13 and earlier, opening the application bundle through LaunchServices
                // is the non-deprecated way to bring the application to the front, even when
                // another application is active. Do nothing when it is already active, so the
                // reopen request has no side effect.
                if ([NSApp isActive])
                    return;

                NSURL *bundle_url = [[NSBundle mainBundle] bundleURL];
                if (bundle_url && [[bundle_url pathExtension] caseInsensitiveCompare:@"app"] == NSOrderedSame) {
                    // Defaults bring the running instance to the front and do not start a copy.
                    [[NSWorkspace sharedWorkspace]
                            openApplicationAtURL:bundle_url
                                   configuration:[NSWorkspaceOpenConfiguration configuration]
                               completionHandler:nil];
                    return;
                }

                // A plain executable has no application bundle for LaunchServices to open.
                // This request is best effort and may not override the active app.
                [[NSRunningApplication currentApplication]
                        activateWithOptions:NSApplicationActivateAllWindows];
            }

            // The parent window when an NSWindow pointer was given, or nil otherwise.
            NSWindow *parent_window(const WindowHandle &parent) {
                if (parent.system != WindowSystem::cocoa || !parent.handle)
                    return nil;
                return static_cast<NSWindow *>(parent.handle);
            }

            // Keeps the parent in front while a modal panel or alert belongs to the application.
            void raise_window(NSWindow *window) {
                if (window)
                    [window makeKeyAndOrderFront:nil];
            }

            // The extensions accepted by a filter list, or nil when it accepts every file.
            NSArray<NSString *> *extensions(const std::vector<std::string> &filters) {
                NSMutableArray<NSString *> *result = [NSMutableArray array];
                for (const detail::filter_pair &filter : detail::filter_pairs(filters)) {
                    std::istringstream in(filter.patterns);
                    std::string pattern;
                    while (in >> pattern) {
                        if (pattern == "*" || pattern == "*.*")
                            return nil; // every file
                        std::string ext = pattern.compare(0, 2, "*.") == 0 ? pattern.substr(2) : pattern;
                        if (ext == "*")
                            return nil;
                        if (!ext.empty() && ![result containsObject:ns(ext)])
                            [result addObject:ns(ext)];
                    }
                }
                return result.count ? result : nil;
            }

            // The filter list as content types. Extensions macOS does not know get a dynamic type,
            // so every extension can be expressed with allowedContentTypes.
            NSArray<UTType *> *content_types(NSArray<NSString *> *exts) {
                NSMutableArray<UTType *> *result = [NSMutableArray array];
                for (NSString *ext in exts) {
                    if (UTType *type = [UTType typeWithFilenameExtension:ext])
                        [result addObject:type];
                }
                return result;
            }

            void restrict(NSSavePanel *panel, const std::vector<std::string> &filters) {
                NSArray<NSString *> *exts = extensions(filters);
                if (!exts)
                    return;
                panel.allowedContentTypes = content_types(exts);
            }

            // The screen-space path of a chosen URL, empty for a cancelled panel.
            std::string path_of(NSURL *url) {
                if (!url)
                    return std::string();
                const char *path = [url fileSystemRepresentation];
                return path ? std::string(path) : std::string();
            }

            std::string directory_of(const std::string &path) {
                const std::string::size_type slash = path.find_last_of("/\\");
                return slash == std::string::npos ? std::string() : path.substr(0, slash);
            }

            std::string file_name_of(const std::string &path) {
                const std::string::size_type slash = path.find_last_of("/\\");
                return slash == std::string::npos ? path : path.substr(slash + 1);
            }

            NSAlertStyle alert_style(Type type) {
                if (type == Type::warning)
                    return NSAlertStyleWarning;
                if (type == Type::error)
                    return NSAlertStyleCritical;
                return NSAlertStyleInformational;
            }

            std::string quote_for_applescript(const std::string &s) {
                std::string result;
                for (char c : s) {
                    if (c == '\\' || c == '"')
                        result += '\\';
                    result += c;
                }
                return result;
            }

        } // namespace


        WindowHandle active_window() {
            @autoreleasepool {
                NSWindow *window = [NSApp keyWindow];
                if (!window)
                    window = [NSApp mainWindow];
                if (window)
                    return WindowHandle(WindowSystem::cocoa, static_cast<void *>(window));
            }
            return WindowHandle();
        }


        namespace {

            int alert(
                    const std::string &title,
                    const std::string &message,
                    Type type,
                    const std::vector<std::string> &buttons,
                    const WindowHandle &parent) {
                @autoreleasepool {
                    NSWindow *owner = parent_window(parent);
                    raise_window(owner);
                    NSAlert *box = [[[NSAlert alloc] init] autorelease];
                    box.messageText = ns(title);
                    box.informativeText = ns(message);
                    box.alertStyle = alert_style(type);
                    for (const std::string &label : buttons)
                        [box addButtonWithTitle:ns(label)];

                    activate();
                    const int response = int([box runModal] - NSAlertFirstButtonReturn);
                    raise_window(owner);
                    return response;
                }
            }

        } // namespace


        std::vector<std::string> open(
                const std::string &title,
                const std::string &default_dir,
                const std::vector<std::string> &filters,
                bool multiple) {
            const WindowHandle parent = active_window();
            @autoreleasepool {
                NSWindow *owner = parent_window(parent);
                raise_window(owner);
                NSOpenPanel *panel = [NSOpenPanel openPanel];
                panel.title = ns(title);
                panel.canChooseFiles = YES;
                panel.canChooseDirectories = NO;
                panel.resolvesAliases = YES;
                panel.allowsMultipleSelection = multiple;
                restrict(panel, filters);
                if (!default_dir.empty() && file_system::is_directory(default_dir))
                    panel.directoryURL = [NSURL fileURLWithPath:ns(default_dir) isDirectory:YES];

                activate();
                std::vector<std::string> files;
                if ([panel runModal] == NSModalResponseOK) {
                    for (NSURL *url in panel.URLs)
                        files.push_back(path_of(url));
                }
                raise_window(owner);
                return files;
            }
        }


        std::string save(
                const std::string &title,
                const std::string &default_file_name,
                const std::vector<std::string> &filters,
                bool confirm_overwrite) {
            (void) confirm_overwrite; // macOS always asks before replacing a file
            const WindowHandle parent = active_window();
            @autoreleasepool {
                NSWindow *owner = parent_window(parent);
                raise_window(owner);
                NSSavePanel *panel = [NSSavePanel savePanel];
                panel.title = ns(title);
                panel.canCreateDirectories = YES;
                restrict(panel, filters);
                panel.extensionHidden = NO;
                panel.allowsOtherFileTypes = YES;

                const std::string name = file_name_of(default_file_name);
                if (!name.empty())
                    panel.nameFieldStringValue = ns(name);
                const std::string directory = directory_of(default_file_name);
                if (!directory.empty() && file_system::is_directory(directory))
                    panel.directoryURL = [NSURL fileURLWithPath:ns(directory) isDirectory:YES];

                activate();
                std::string path;
                if ([panel runModal] == NSModalResponseOK)
                    path = path_of(panel.URL);
                raise_window(owner);
                return path;
            }
        }


        std::string open_folder(
                const std::string &title,
                const std::string &default_dir) {
            const WindowHandle parent = active_window();
            @autoreleasepool {
                NSWindow *owner = parent_window(parent);
                raise_window(owner);
                NSOpenPanel *panel = [NSOpenPanel openPanel];
                panel.title = ns(title);
                panel.canChooseFiles = NO;
                panel.canChooseDirectories = YES;
                panel.canCreateDirectories = YES;
                panel.allowsMultipleSelection = NO;
                if (!default_dir.empty() && file_system::is_directory(default_dir))
                    panel.directoryURL = [NSURL fileURLWithPath:ns(default_dir) isDirectory:YES];

                activate();
                std::string path;
                if ([panel runModal] == NSModalResponseOK)
                    path = path_of(panel.URL);
                raise_window(owner);
                return path;
            }
        }


        void notify(const std::string &title, const std::string &message, Type type) {
            (void) type; // the notification style is chosen by the system
            @autoreleasepool {
                // osascript posts the notification for both bundled and plain executables.
                NSString *script = [NSString stringWithFormat:@"display notification \"%@\" with title \"%@\"",
                                    ns(quote_for_applescript(message)), ns(quote_for_applescript(title))];
                NSTask *task = [[[NSTask alloc] init] autorelease];
                task.executableURL = [NSURL fileURLWithPath:@"/usr/bin/osascript"];
                task.arguments = @[@"-e", script];
                [task launchAndReturnError:nil];
            }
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


    } // namespace dialog

} // namespace easy3d
