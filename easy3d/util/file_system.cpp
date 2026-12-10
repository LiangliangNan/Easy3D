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

#include <easy3d/util/file_system.h>
#include <easy3d/util/string.h>
#include <easy3d/util/logging.h>

#include <fstream>
#include <algorithm>
#include <cstring>
#include <ctime>	    // for get_time_string()

#ifdef WIN32
#include <io.h>
#include <direct.h>   // for _mkdir
#include <sys/stat.h> // for _stat64
#include <ShlObj.h>   // for SHGetFolderPathA
#else
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#include <cstdio>
#include <pwd.h>
#endif

#ifdef __APPLE__
#include <libproc.h>
#endif

#ifndef PATH_MAX
#define PATH_MAX 1024
#endif



namespace easy3d {

    namespace file_system {

        // Platform separators are implementation details of this file; callers use
        // native_path_separator().
        static const char UNIX_PATH_SEPARATOR = '/';
        static const char WINDOWS_PATH_SEPARATOR = '\\';

        static const char* const PATH_SEPARATORS = "/\\";
        static const unsigned int PATH_SEPARATORS_LEN = 2;


        //_______________________OS-dependent functions__________________________


        bool is_file(const std::string& filename) {
            struct stat statbuf{};
            if (::stat(filename.c_str(), &statbuf) != 0)
                return false;   // path does not exist
    #ifdef _WIN32
            return (statbuf.st_mode & S_IFREG);
    #else
            return S_ISREG(statbuf.st_mode);
    #endif
        }


        bool is_directory(const std::string& path) {
            if (path.empty()) // an empty path names nothing
                return false;
            if (path == path_root(path)) // already the root of the path
                return true;
            struct stat statbuf{};
            if (::stat(path.c_str(), &statbuf) != 0)
                return false;   // path does not exist
    #ifdef _WIN32
            return (statbuf.st_mode & S_IFDIR);
    #else
            return S_ISDIR(statbuf.st_mode);
    #endif
        }


        // A path ending with a separator is resolved rather than tested as a link (POSIX follows the link
        // then), so link handling works on a form without trailing separators.
        static std::string without_trailing_separators(const std::string& path) {
            if (path.empty() || path == path_root(path))
                return path;
            const std::string root = path_root(path);
            std::string result(path);
            while (result.size() > root.size() &&
                   (result.back() == UNIX_PATH_SEPARATOR || result.back() == WINDOWS_PATH_SEPARATOR))
                result.pop_back();
            return result;
        }


        // True if 'path' itself is a link (a symbolic link, or on Windows a junction or another reparse
        // point), i.e., not the file or directory it may point to.
        static bool is_symlink(const std::string& path) {
            const std::string link = without_trailing_separators(path);
            if (link.empty())
                return false;
    #ifdef _WIN32
            const DWORD attributes = ::GetFileAttributesA(link.c_str());
            return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    #else
            struct stat statbuf{};
            return ::lstat(link.c_str(), &statbuf) == 0 && S_ISLNK(statbuf.st_mode);
    #endif
        }


        bool create_directory(const std::string& dir) {
            if (dir.empty()) {
                LOG(WARNING) << "could not create directory: an empty path was given";
                return false;
            }
            if (is_directory(dir)) {
                LOG(WARNING) << "directory already exists: " << dir;
                return true;
            }

            // make sure the parent directory exists. A single-name relative path (e.g., "a") has no
            // parent to create, so the recursion stops there.
            const std::string parent_dir = parent_directory(dir);
            if (!parent_dir.empty() && parent_dir != dir && !is_directory(parent_dir))
                create_directory(parent_dir);

    #ifdef WIN32
            if (::_mkdir(dir.c_str()) == 0) { // use '_wmkdir()' for Multi-Byte Character Set
    #else
            if (::mkdir(dir.c_str(), S_IRWXU | S_IRGRP | S_IXGRP) == 0) {
    #endif
                return true;
            }

			LOG(WARNING) << "could not create directory: " << dir;
            return false;
        }

        bool delete_contents(const std::string& path) {
            // A link is not the directory it points to: nothing of its target's contents is deleted.
            if (!is_directory(path) || is_symlink(path))
                return true; // no need to delete

            std::vector<std::string> entries;
            get_directory_entries(path, entries, false);
            for (const auto& e : entries) {
                const std::string entry = join_path(path, e);
                if (is_directory(entry)) {
                    if (!delete_directory(entry)) {
						LOG(WARNING) << "could not delete subdirectory: " << entry;
                        return false;
                    }
                }
                else {
                    if (!delete_file(entry)) {
						LOG(WARNING) << "could not delete file: " << entry;
                        return false;
                    }
                }
            }
            return true;
        }

        bool delete_directory(const std::string& path) {
            if (!is_directory(path))
                return true; // no need to delete

            // A link to a directory is reported as a directory, but deleting it removes the link only: the
            // directory it points to, and everything in it, is left untouched.
            if (is_symlink(path)) {
                const std::string link = without_trailing_separators(path);
    #ifdef _WIN32
                // '_unlink()' fails on a directory link, while 'RemoveDirectoryA()' removes the link itself.
                return (::_unlink(link.c_str()) == 0) || (::RemoveDirectoryA(link.c_str()) != 0);
    #else
                return (::unlink(link.c_str()) == 0);
    #endif
            }

            // delete contents first
            if (!delete_contents(path))
                return false;

    #ifdef WIN32
            return (::_rmdir(path.c_str()) == 0);
    #else
            return (::rmdir(path.c_str()) == 0);
    #endif
        }

        bool delete_file(const std::string& filename) {
    #ifdef WIN32
            return (::_unlink(filename.c_str()) == 0);  // you can also use "remove()"
    #else
            return (::unlink(filename.c_str()) == 0);  // you can also use "remove()"
    #endif
        }


        std::string current_working_directory() {
            char path[PATH_MAX] = { 0 };
#ifdef WIN32
            if (!::_getcwd(path, PATH_MAX))
                return std::string();
#else
            if (!::getcwd(path, PATH_MAX))
                return std::string();
#endif
            return std::string(path);
        }


        bool set_current_working_directory(const std::string& path) {
    #ifdef WIN32
            return (::_chdir(path.c_str()) == 0); // // use '_wchdir()' for Multi-Byte Character Set
    #else
            return (::chdir(path.c_str()) == 0); // // use '_wchdir()' for Multi-Byte Character Set
    #endif
        }


        std::string home_directory() {
            char path[PATH_MAX] = { 0 };
            // TODO: Use HOME environment variable?
    #ifdef _WIN32
            // SHGetFolderPathA seems to expect non-wide chars
            // http://msdn.microsoft.com/en-us/library/bb762181(VS.85).aspx
            // FIXME: Max length of home path?
            if (!SUCCEEDED(::SHGetFolderPathA(nullptr, CSIDL_APPDATA, nullptr, 0, path)))
                LOG(WARNING) << "could not determine home directory";
    #else // _WIN32
            uid_t user_id = ::geteuid();
            struct passwd* user_info = ::getpwuid(user_id);
            if (user_info == nullptr || user_info->pw_dir == nullptr)
				LOG(WARNING) << "could not determine home directory";
            // the entry point above only warns when no home directory is known: do not dereference it here
            if (user_info != nullptr && user_info->pw_dir != nullptr)
                std::strncpy(path, user_info->pw_dir, PATH_MAX - 1);
            path[PATH_MAX - 1] = 0;
    #endif // _WIN32

            return path;
        }


        std::string executable() {
            char path[PATH_MAX] = { 0 };
    #ifdef _WIN32
            // When NULL is passed to GetModuleHandle, the handle of the exe itself is returned
            HMODULE hModule = GetModuleHandle(nullptr);
            if (hModule) {
                GetModuleFileName(hModule, path, MAX_PATH);
                return path;
            }
    #elif defined (__APPLE__)
            pid_t pid = getpid();
            // proc_pidpath() gets the full process name including directories to the
            // executable and the full executable name.
            int ret = proc_pidpath(pid, path, sizeof(path));
            if (ret > 0)
                return path;
    #else
            ssize_t count = readlink("/proc/self/exe", path, PATH_MAX);
            if (count != -1)
                return path;
    #endif // _WIN32
            // If failed, simply returns current working directory.
            return current_working_directory();
        }


        std::string executable_directory() {
            return parent_directory(executable());
        }


        bool rename_file(const std::string& old_name, const std::string& new_name) {
            if (is_file(new_name)) {
                return false;
            }
            return (::rename(old_name.c_str(), new_name.c_str()) == 0);
        }


        time_t time_stamp(const std::string& file_or_dir) {
            struct stat buffer{};
            if (!stat(file_or_dir.c_str(), &buffer))
                return (buffer.st_mtime);
            return 0;
        }

        std::string time_string(const std::string& file_or_dir) {
            time_t stamp = time_stamp(file_or_dir);
            if (stamp != 0) {
                struct tm* timeinfo = localtime(&stamp);
                std::string tstr = asctime(timeinfo);
                //return tstr;
                return tstr.substr(0, tstr.length() - 1); // discard the terminating null-character
            }
            else
                return "Unknown. Error occurred.";
        }

        std::ifstream::pos_type file_size(const std::string& filename) {
            std::ifstream in(filename, std::ifstream::ate | std::ifstream::binary);
            return in.tellg();
        }


        // Internal helper: lists the immediate entries of a directory without recursion.
        static void get_directory_entries(const std::string& dir, std::vector<std::string>& contents) {
            if (!is_directory(dir)) {
                LOG(WARNING) << "directory does not exist: " << dir;
                return;
            }

    #if defined(WIN32) && !defined(__CYGWIN__)

            std::string path = dir + "/*.*";
            _finddata_t data;
            intptr_t handle = _findfirst(path.c_str(), &data);
            if (handle != -1) {
                do {
                    // "." and ".." always seem to be there on Windows
                    if (std::strcmp(data.name, ".") != 0 && std::strcmp(data.name, "..") != 0)
                        contents.push_back(data.name);
                } while (_findnext(handle, &data) != -1);

                _findclose(handle);
            }
    #else
            DIR *handle = opendir(dir.c_str());
            if (handle)
            {
                dirent *rc;
                while ((rc = readdir(handle)) != nullptr) {
                    // some OSs (e.g., macOS) may include ".", "..", and ".DS_Store" in directory entries
                    if (std::strcmp(rc->d_name, ".") != 0 && std::strcmp(rc->d_name, "..") != 0 && std::strcmp(rc->d_name, ".DS_Store") != 0)
                        contents.emplace_back(rc->d_name);
                }
                closedir(handle);
            }
    #endif
        }


        //_______________________OS-independent functions__________________________


        std::string extension(const std::string& file_name, bool lowercase) {
            auto dot = file_name.find_last_of('.');
            auto slash = file_name.find_last_of(PATH_SEPARATORS);
            if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
                return "";

            std::string ext(file_name.begin() + static_cast<long>(dot) + 1, file_name.end());
            if (lowercase)
                return string::to_lowercase(ext);
            else
                return ext;
        }

        std::string base_name(const std::string& file_path) {
            const std::string& simpleName = simple_name(file_path);
            return name_less_extension(simpleName);
        }

        std::string parent_directory(const std::string& file_name) {
            std::string::size_type slash = file_name.find_last_of(PATH_SEPARATORS);
            if (slash == std::string::npos)
                return "";
            else
                return std::string(file_name, 0, slash);
        }

        std::string join_path(const std::string& dir, const std::string& entry) {
            if (dir.empty())
                return entry;
            if (dir.back() == UNIX_PATH_SEPARATOR || dir.back() == WINDOWS_PATH_SEPARATOR)
                return dir + entry;
            return dir + UNIX_PATH_SEPARATOR + entry;
        }


        std::string append_path(const std::string& dir, const std::string& entry) {
            if (dir.empty())
                return entry;
            const char separator = native_path_separator();
            std::string result(dir);
            if (result.back() != UNIX_PATH_SEPARATOR && result.back() != WINDOWS_PATH_SEPARATOR)
                result.push_back(separator);
            for (char c : entry) {
                if (c == UNIX_PATH_SEPARATOR || c == WINDOWS_PATH_SEPARATOR)
                    result.push_back(separator);
                else
                    result.push_back(c);
            }
            return result;
        }


        std::string simple_name(const std::string& file_name) {
            auto slash = file_name.find_last_of(PATH_SEPARATORS);
            if (slash == std::string::npos)
                return file_name;
            else
                return std::string(file_name.begin() + static_cast<long>(slash) + 1, file_name.end());
        }


        // strip one level of extension from the filename.
        std::string name_less_extension(const std::string& file_name)
        {
            auto dot = file_name.find_last_of('.');
            auto slash = file_name.find_last_of(PATH_SEPARATORS);        // Finds forward slash *or* backslash
            if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
                return file_name;

            return std::string(file_name.begin(), file_name.begin() + static_cast<long>(dot));
        }


        // strip all extensions from the filename.
        std::string name_less_all_extensions(const std::string& file_name) {
            // Finds start search position: from last slash, or the beginning of the string if none found
            std::string::size_type startPos = file_name.find_last_of(PATH_SEPARATORS);  // Finds forward slash *or* backslash
            if (startPos == std::string::npos)
                startPos = 0;
            std::string::size_type dot = file_name.find_first_of('.', startPos);        // Finds *FIRST* dot from start pos
            if (dot == std::string::npos)
                return file_name;

            return std::string(file_name.begin(), file_name.begin() + static_cast<long>(dot));
        }

        std::string replace_extension(std::string const& file_name, std::string const& ext)
        {
            std::size_t slashpos = file_name.find_last_of(PATH_SEPARATORS);
            if (slashpos == std::string::npos)
                slashpos = 0;

            std::size_t dotpos = file_name.find_last_of('.');
            if (dotpos == std::string::npos || dotpos < slashpos)
                return file_name + "." + ext;

            return file_name.substr(0, dotpos) + "." + ext;
        }

        std::string path_root(const std::string& path) {
            // Test for unix root
            if (path.empty())
                return "";
            if (path[0] == '/')
                return "/";
            // Now test for Windows root
            if (path.length() < 2)
                return "";
            if (path[1] == ':') {
                // We should check that path[0] is a letter, but as ':' is invalid in paths in other cases, that's not a problem.
                return path.substr(0, 2);
            }

            return "";
        }

        bool is_absolute_path(const std::string& path) {
            if (path.empty())
                return false;
            // Unix-like OS: /path/to/file
            if (path.front() == '/')
                return true;
            // Windows: \\server\user\file
            if (path.size() > 1 && path[0] == '\\' && path[1] == '\\') {
                return true;
            }
            // Windows: X:\path\to\file
            if (path.size() > 2 && ::isalpha(path[0]) && path[1] == ':' &&
                path[2] == '\\') {
                return true;
            }
            return false;
        }

        //\cond
        namespace internal {
            /** Helper to iterate over elements of a path (including Windows' root, if any). **/
            class PathIterator {
            public:
                explicit PathIterator(const std::string & v);
                bool valid() const { return start!=end; }
                PathIterator & operator++();
                std::string operator*();

            protected:
                std::string::const_iterator end;     ///< End of path string
                std::string::const_iterator start;   ///< Points to the first char of an element, or ==end() if no more
                std::string::const_iterator stop;    ///< Points to the separator after 'start', or ==end()

                /// Iterate until 'it' points to something different from a separator
                std::string::const_iterator skipSeparators(std::string::const_iterator it);
                std::string::const_iterator next(std::string::const_iterator it);
            };

            PathIterator::PathIterator(const std::string & v) : end(v.end()), start(v.begin()), stop(v.begin()) { operator++(); }
            PathIterator& PathIterator::operator++()
            {
                if (!valid()) return *this;
                start = skipSeparators(stop);
                if (start != end) stop = next(start);
                return *this;
            }

            std::string PathIterator::operator*()
            {
                if (!valid())
                    return "";
                return std::string(start, stop);
            }

            std::string::const_iterator PathIterator::skipSeparators(std::string::const_iterator it)
            {
                for (; it!=end && std::find_first_of(it, it+1, PATH_SEPARATORS, PATH_SEPARATORS+PATH_SEPARATORS_LEN) != it+1; ++it) {}
                return it;
            }

            std::string::const_iterator PathIterator::next(std::string::const_iterator it)
            {
                return std::find_first_of(it, end, PATH_SEPARATORS, PATH_SEPARATORS+PATH_SEPARATORS_LEN);
            }
        }
        //\endcond

        //std::string testA = relative_path("C:\\a\\b", "C:\\a/b/d/f");       // d/f
        //std::string testB = relative_path("C:\\a\\d", "C:\\a/b/d/f");       // ../b/d/f
        //std::string testC = relative_path("C:\\ab", "C:\\a/b/d/f");         // ../a/b/d/f
        //std::string testD = relative_path("a/d", "a/d");                    // ""
        //std::string testE = relative_path("a", "a/d");                      // ../d
        //std::string testF = relative_path("C:/a/b", "a/d");                 // Precondition fail. Returns d.
        //std::string testG = relative_path("/a/b", "a/d");                   // Precondition fail. Returns d.
        //std::string testH = relative_path("a/b", "/a/d");                   // Precondition fail. Returns d.
        //
        // See Qt's QDir::absoluteFilePath(), QDir::relativeFilePath() ...
        std::string relative_path(const std::string& from_path, const std::string& to_path) {
            // This implementation is not 100% robust, and should be replaced with C++0x "std::path" as soon as possible.

            // Definition: an "element" is a part between slashes. Ex: "/a/b" has two elements ("a" and "b").
            // Algorithm:
            // 1. If paths are neither both absolute nor both relative, we need to make them absolute.
            // 2. If both paths are absolute and root isn't the same (for Windows only, as roots are of the type "C:", "D:"), then the operation is impossible. Return.
            // 3. Iterate over two paths elements until elements are equal
            // 4. For each remaining element in "from", add ".." to result
            // 5. For each remaining element in "to", add this element to result

            // 1 & 2
            const std::string& from = absolute_path(from_path);
            const std::string& to = absolute_path(to_path);

            const std::string root = path_root(from);
            if (root != path_root(to)) {
				LOG(WARNING) << "could not convert to relative path. From=" << from << ", To=" << to << ". Returning 'to' unchanged.";
                return simple_name(to);
            }

            // 3
            internal::PathIterator itFrom(from), itTo(to);
            // Iterators may point to Windows roots. As we tested they are equal, there is no need to ++itFrom and ++itTo.
            // However, if we got a Unix root, we must add it to the result.
            std::string res(root == "/" ? "/" : "");
            for(; itFrom.valid() && itTo.valid() && *itFrom==*itTo; ++itFrom, ++itTo) {}

            // 4
            for(; itFrom.valid(); ++itFrom) res += "../";

            // 5
            for(; itTo.valid(); ++itTo) res += *itTo + "/";

            // Remove trailing slash before returning
            if (!res.empty() && std::find_first_of(res.rbegin(), res.rbegin()+1, PATH_SEPARATORS, PATH_SEPARATORS+PATH_SEPARATORS_LEN) != res.rbegin()+1)
            {
                return res.substr(0, res.length()-1);
            }
            return res;
        }


        std::string absolute_path(const std::string& path)
        {
            char resolved_path[PATH_MAX] = { 0 };
    #if defined(WIN32)  && !defined(__CYGWIN__)
            if (_fullpath(resolved_path, path.c_str(), PATH_MAX) != 0)
                return resolved_path;
            else {
                LOG(WARNING) << "invalid path: " << path;
                return path;
            }
    #else
            char* result = realpath(path.c_str(), resolved_path);
            if (result)
                return std::string(resolved_path);
            else
                return path;
    #endif
        }


        std::string convert_to_windows_style(const std::string& path) {
            std::string new_fileName(path);

            std::string::size_type slash = 0;
            while ((slash = new_fileName.find_first_of(UNIX_PATH_SEPARATOR, slash)) != std::string::npos)
            {
                new_fileName[slash] = WINDOWS_PATH_SEPARATOR;
            }
            return new_fileName;
        }

        std::string convert_to_unix_style(const std::string& path) {
            std::string new_fileName(path);

            std::string::size_type slash = 0;
            while ((slash = new_fileName.find_first_of(WINDOWS_PATH_SEPARATOR, slash)) != std::string::npos)
            {
                new_fileName[slash] = UNIX_PATH_SEPARATOR;
            }

            return new_fileName;
        }

        char native_path_separator() {
    #if defined(WIN32) && !defined(__CYGWIN__)
            return WINDOWS_PATH_SEPARATOR;
    #else
            return UNIX_PATH_SEPARATOR;
    #endif
        }

        bool is_native_style(const std::string& path) {
    #if defined(WIN32) && !defined(__CYGWIN__)
            return path.find(UNIX_PATH_SEPARATOR) == std::string::npos; // return true if no unix style slash exist
    #else
            return path.find(WINDOWS_PATH_SEPARATOR) == std::string::npos; // return true if no windows style backslash exist
    #endif
        }


        std::string convert_to_native_style(const std::string& path) {
    #if defined(WIN32) && !defined(__CYGWIN__)
            return convert_to_windows_style(path);
    #else
            return convert_to_unix_style(path);
    #endif
        }


        void get_directory_entries(
            const std::string& dir, std::vector<std::string>& result, bool recursive
        )
        {
            result.clear();
            get_directory_entries(dir, result);
            if (recursive) {
                for (unsigned int i = 0; i < result.size(); i++) {
                    const std::string path = join_path(dir, result[i]);
                    if (is_directory(path)) {
                        std::vector<std::string> entries;
                        // no need recursion because 'result' is continuously growing and
                        // the new entries are continuously checked.
                        get_directory_entries(path, entries);
                        for (const auto& e : entries)
                            result.push_back(join_path(result[i], e));
                    }
                }
            }
        }

        void get_files(const std::string& dir, std::vector<std::string>& result, bool recursive) {
            result.clear();
            std::vector<std::string> entries;
            get_directory_entries(dir, entries, recursive);
            for (const auto& e : entries) {
                const std::string name = join_path(dir, e);
                if (is_file(name))
                    result.push_back(e);
            }
        }

        void get_sub_directories(const std::string& dir, std::vector<std::string>& result, bool recursive) {
            result.clear();
            std::vector<std::string> entries;
            get_directory_entries(dir, entries, recursive);
            for (const auto& e : entries) {
                const std::string name = join_path(dir, e);
                if (is_directory(name))
                    result.push_back(e); // simple name, like get_files()
            }
        }

        bool copy_file(const std::string& original, const std::string& copy) {
            // TODO: use read() and write() functions. See read_file_to_string() and write_string_to_file()
            std::ifstream in(original.c_str(), std::ios::binary);
            if (in.fail()) {
                LOG(WARNING) << "could not open file: " << original;
                return false;
            }
            std::ofstream out(copy.c_str(), std::ios::binary);
            if (out.fail()) {
                LOG(WARNING) << "could not open file: " << copy;
                return false;
            }

            // a byte copy: the text-mode loop this replaces re-wrote every line and corrupted
            // binary content (and stopped at the first embedded newline)
            char buffer[8192];
            while (in.good()) {
                in.read(buffer, sizeof(buffer));
                const std::streamsize got = in.gcount();
                if (got > 0)
                    out.write(buffer, got);
            }

            return out.good();
        }

        bool file_contains_string(const std::string& file_name, const std::string& x) {
            std::ifstream in(file_name.c_str());
            std::string buff;
            while (in) {
                getline(in, buff);
                if (buff.find(x) != std::string::npos)
                    return true;
            }
            return false;
        }


        void read_file_to_string(const std::string& filename, std::string& data) {
            std::ifstream in(filename.c_str(), std::fstream::binary);
            if (in.fail()) {
				LOG(WARNING) << "could not open file: " << filename;
                return;
            }

            in.seekg(0, std::ios::end);
            const std::fstream::pos_type length = in.tellg();
            if (length < std::fstream::pos_type(0)) {
                // tellg() reports -1 when the size is unknown (a directory or a stream):
                // resizing by it would ask for an impossible allocation
                LOG(WARNING) << "could not determine the size of file: " << filename;
                return;
            }
            in.seekg(0, std::ios::beg);
            if (length == std::fstream::pos_type(0)) {
                data.clear();
                return;
            }
            data.resize(std::size_t(length));
            in.read(&(data[0]), length);
            in.close();
        }

        void write_string_to_file(const std::string& data, const std::string& filename) {
			std::ofstream out(filename.c_str(), std::ios::binary);
			if (out.fail()) {
				LOG(WARNING) << "could not open file: " << filename;
				return;
			}
			out.write(data.c_str(), static_cast<long>(data.length()));
			out.close();
        }

    }

} // namespace easy3

