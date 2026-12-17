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
                if (@available(macOS 14.0, *))
                    [NSApp activate];
                else
                    [NSApp activateIgnoringOtherApps:YES];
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

            // The filter list as content types. Unknown extensions have no type, so the caller
            // falls back to the plain extension list for those.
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
                NSArray<UTType *> *types = content_types(exts);
                if (types.count == exts.count)
                    panel.allowedContentTypes = types;
                else {
                    // Extensions macOS has no type for (e.g. the project's own formats) can only
                    // be expressed as plain extensions.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
                    panel.allowedFileTypes = exts;
#pragma clang diagnostic pop
                }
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


        namespace {

            int alert(
                    const std::string &title,
                    const std::string &message,
                    Type type,
                    const std::vector<std::string> &buttons) {
                @autoreleasepool {
                    NSAlert *box = [[[NSAlert alloc] init] autorelease];
                    box.messageText = ns(title);
                    box.informativeText = ns(message);
                    box.alertStyle = alert_style(type);
                    for (const std::string &label : buttons)
                        [box addButtonWithTitle:ns(label)];

                    activate();
                    return int([box runModal] - NSAlertFirstButtonReturn);
                }
            }

        } // namespace


        std::vector<std::string> open(
                const std::string &title,
                const std::string &default_directory,
                const std::vector<std::string> &filters,
                bool multiple) {
            @autoreleasepool {
                NSOpenPanel *panel = [NSOpenPanel openPanel];
                panel.title = ns(title);
                panel.canChooseFiles = YES;
                panel.canChooseDirectories = NO;
                panel.resolvesAliases = YES;
                panel.allowsMultipleSelection = multiple;
                restrict(panel, filters);
                if (!default_directory.empty() && file_system::is_directory(default_directory))
                    panel.directoryURL = [NSURL fileURLWithPath:ns(default_directory) isDirectory:YES];

                activate();
                std::vector<std::string> files;
                if ([panel runModal] == NSModalResponseOK) {
                    for (NSURL *url in panel.URLs)
                        files.push_back(path_of(url));
                }
                return files;
            }
        }


        std::string save(
                const std::string &title,
                const std::string &default_file_name,
                const std::vector<std::string> &filters,
                bool confirm_overwrite) {
            (void) confirm_overwrite; // macOS always asks before replacing a file
            @autoreleasepool {
                NSSavePanel *panel = [NSSavePanel savePanel];
                panel.title = ns(title);
                panel.canCreateDirectories = YES;
                panel.extensionHidden = NO;
                panel.allowsOtherFileTypes = YES;
                restrict(panel, filters);

                const std::string name = file_name_of(default_file_name);
                if (!name.empty())
                    panel.nameFieldStringValue = ns(name);
                const std::string directory = directory_of(default_file_name);
                if (!directory.empty() && file_system::is_directory(directory))
                    panel.directoryURL = [NSURL fileURLWithPath:ns(directory) isDirectory:YES];

                activate();
                if ([panel runModal] != NSModalResponseOK)
                    return std::string();
                return path_of(panel.URL);
            }
        }


        std::string open_folder(const std::string &title, const std::string &default_directory) {
            @autoreleasepool {
                NSOpenPanel *panel = [NSOpenPanel openPanel];
                panel.title = ns(title);
                panel.canChooseFiles = NO;
                panel.canChooseDirectories = YES;
                panel.canCreateDirectories = YES;
                panel.allowsMultipleSelection = NO;
                if (!default_directory.empty() && file_system::is_directory(default_directory))
                    panel.directoryURL = [NSURL fileURLWithPath:ns(default_directory) isDirectory:YES];

                activate();
                if ([panel runModal] != NSModalResponseOK)
                    return std::string();
                return path_of(panel.URL);
            }
        }


        void notify(const std::string &title, const std::string &message, Type type) {
            (void) type; // the notification centre picks the presentation
            @autoreleasepool {
                // A bundled application posts to the notification centre itself. A plain
                // executable (a tutorial binary) has no identity to post under, so the AppleScript
                // notifier stands in.
                if ([[NSBundle mainBundle] bundleIdentifier]) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
                    NSUserNotification *note = [[[NSUserNotification alloc] init] autorelease];
                    note.title = ns(title);
                    note.informativeText = ns(message);
                    [[NSUserNotificationCenter defaultUserNotificationCenter] deliverNotification:note];
#pragma clang diagnostic pop
                    return;
                }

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
                const std::string &default_directory,
                const std::vector<std::string> &filters) {
            const std::vector<std::string> files = open(title, default_directory, filters, false);
            return files.empty() ? std::string() : files.front();
        }


        Response message(const std::string &title, const std::string &message, Choice choice, Type type) {
            const int count = detail::button_count(choice);
            std::vector<std::string> buttons;
            buttons.reserve(count);
            for (int i = 0; i < count; ++i)
                buttons.push_back(detail::button_label(choice, i));

            const int pressed = alert(title, message, type, buttons);
            if (pressed >= 0 && pressed < count)
                return detail::response_of(choice, pressed);
            return Response::cancel;
        }

    } // namespace dialog

} // namespace easy3d
