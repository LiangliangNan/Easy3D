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


#ifndef EASY3D_UTIL_FILE_SYSTEM_H
#define EASY3D_UTIL_FILE_SYSTEM_H

#include <string>
#include <vector>
#include <fstream>


namespace easy3d {

    /**
     * \brief A very basic filesystem implementation.
     * \namespace easy3d::file_system
     * \sa ghc::filesystem - A C++17-like filesystem implementation for C++11/C++14/C++17
     *          https://github.com/gulrak/filesystem/blob/master/include/ghc/filesystem.hpp
     */
    namespace file_system {

        /**
         * \brief Tests if 'path' is an existing file.
         * \param path The full path of a file (including file extension).
         * \return True if \p path exists and is a regular file.
         */
        bool    is_file(const std::string& path);

        /**
         * \brief Tests if 'path' is an existing directory.
         * \param path The full path of a directory.
         * \return True if \p path exists and is a directory (a filesystem root is considered a directory,
         *         an empty path is not).
         * \note Symbolic links are followed here, so a link to a directory is reported as a directory.
         *       delete_directory() and delete_contents() do not follow links.
         */
        bool	is_directory(const std::string& path);

        /**
         * \brief Creates a directory named 'path'.
         * \param path The full path of the directory to be created.
         * \return True if the directory exists or was created successfully.
         */
        bool	create_directory(const std::string& path);

        /**
         * \brief Deletes the file 'path'.
         * \param path The path of a file. It may be absolute or relative to the current working directory.
         * \return True if the file was removed; false if it does not exist or cannot be removed.
         * \sa delete_directory(), delete_contents().
         */
        bool	delete_file(const std::string& path);

        /**
         * \brief Deletes the directory 'path' (including its contents, recursively).
         * \param path The path of a directory. It may be absolute or relative to the current working directory.
         * \return True if the directory was removed, or if there is no directory at \p path (nothing to
         *         delete, also when \p path is empty or names a file); false if removal failed.
         * \note If \p path is a link (e.g., a symbolic link to a directory), the link itself is removed and
         *       the directory it points to, with its contents, is left untouched.
         * \sa delete_file(), delete_contents().
         */
        bool	delete_directory(const std::string& path);

        /**
         * \brief Deletes the contents of the directory 'path' (the directory will not be deleted).
         * \param path The path of a directory. It may be absolute or relative to the current working directory.
         * \return True if the contents were removed, or if the path is not a directory (nothing to delete,
         *         also when \p path is empty or names a file); false if removal failed.
         * \note A link is not followed: the contents of the directory it points to are left untouched. A link
         *       that is an entry of \p path is removed like any other entry.
         * \sa delete_file(), delete_directory().
         */
        bool	delete_contents(const std::string& path);

        /**
         * \brief Queries the entries of a directory (including subdirectories and files).
         * \param path The full path of a directory.
         * \param entries Return the entries of the directory. Result strings are simple names (i.e.,
         *        without the \p path part, e.g., cat.png).
         * \param recursive Performs the query recursively if true.
         * \sa get_files(), get_sub_directories().
         */
        void	get_directory_entries(const std::string& path, std::vector<std::string>& entries, bool recursive);

        /**
         * \brief Queries file entries of a directory 'path'.
         * \param path The full path of a directory.
         * \param files Return the file entries of 'path'. Result strings are simple names (i.e.,
         *        without the 'path' part, e.g., cat.png).
         * \param recursive Perform the query recursively if true.
         * \sa get_directory_entries(), get_sub_directories().
         */
        void	get_files(const std::string& path, std::vector<std::string>& files, bool recursive);

        /**
         * \brief Query subdirectory entries of a directory 'path'.
         * \param path The full path of a directory.
         * \param subs Return the subdirectory entries of 'path'. Result strings are only the
         *        names of the subdirectories (i.e., without the 'path' part).
         * \param recursive Perform the query recursively if true.
         * \sa get_directory_entries(), get_files().
         */
        void	get_sub_directories(const std::string& path, std::vector<std::string>& subs, bool recursive);

        /**
         * \brief Query the current working directory.
         * \return The string representing the current working directory.
         */
        std::string current_working_directory() ;

        /**
         * \brief Set the current working directory.
         * \param path The string representing the new current working directory.
         * \return true on success.
         */
        bool    set_current_working_directory(const std::string& path);

        /**
         * \brief Query the home path for the current user.
         * \return The string representing the home directory of the current user.
         */
        std::string home_directory();

        /**
         * \brief Query the name of *this* executable.
         * \return The string representing the full path of this executable, e.g., C:/a/b/c.exe
         */
        std::string executable();

        /**
         * \brief Query the directory where the executable file is located.
         * \return The string representing the directory in which the executable resides.
         */
        std::string executable_directory();

        /**
         * \brief Rename the file from 'old_name' to 'new_name'.
         * \param old_name The full path of the file to be renamed.
         * \param new_name The full path of the new name.
         * \return true on success.
         */
        bool    rename_file(const std::string& old_name, const std::string& new_name);

        /**
         * \brief Query the time stamp of a file or directory.
         * \param path The full path of the file or directory.
         * \return The time stamp.
         */
        time_t	time_stamp(const std::string& path);

        /**
         * \brief Query the time stamp of a file or directory as a string.
         * \param path The full path of the file or directory.
         * \return The string of the time stamp.
         */
        std::string time_string(const std::string& path);

        /**
         * \brief Query the size of the file.
         * \param path The full path of the file.
         * \return The size of the file (in bytes).
         */
        std::ifstream::pos_type file_size(const std::string& path);

        /**
         * \brief Query the parent path from the full name of a file or directory
         *        (e.g., /a/b/c.Ext => /a/b)
         * \param path The full path of the file or directory.
         * \return The string of the parent path.
         */
        std::string parent_directory(const std::string& path) ;

        /**
         * \brief Joins a directory and the name of one of its entries (a file or a subdirectory).
         * \param dir The path of the directory. It may be empty and may end with a separator.
         * \param entry The name of the entry in \p dir.
         * \return The joined path, with exactly one separator: a trailing separator in \p dir is reused
         *         ("dir" and "dir/" both give "dir/file"), and an empty \p dir gives \p entry.
         */
        std::string join_path(const std::string& dir, const std::string& entry) ;

        /**
         * \brief Joins a directory and the name of one of its entries with the path separator
         *        of the current platform.
         * \param dir The path of the directory. It may be empty and may end with a separator.
         * \param entry The name of the entry in \p dir. Its '/' and '\\' separators are rewritten
         *        to the separator of the current platform, so the result keeps one style.
         * \return The joined path with exactly one separator before the entry: a trailing
         *         separator in \p dir is reused, and an empty \p dir gives \p entry.
         * \note Prefer this to join_path() when the result is logged or shown to the user:
         *       join_path() always inserts '/', so on Windows a directory with backslashes ends
         *       up in a mixed form such as "C:\\Users\\me\\AppData/Roaming/Mapple".
         */
        std::string append_path(const std::string& dir, const std::string& entry) ;

        /**
         * \brief Query the file extension without dot (e.g., /a/b/c.Ext => Ext).
         * \param path The full path of a file.
         * \param lower Converts the string to lower case if true.
         * \return The string of the file extension.
         */
        std::string extension(const std::string& path, bool lower = true) ;

        /**
         * \brief Gets file name without path but with extension (e.g., /a/b/c.Ext => c.Ext)
         * \param path The full path of a file.
         * \return The string of the file name without path but with extension.
         */
        std::string simple_name(const std::string& path) ;

        /**
         * \brief Gets file name without path and last extension
         *        (e.g., c:/file.ext1.ext2 => file.ext1; /a/b/c.Ext => c).
         * \param path The full path of a file.
         * \return The string of the file name without path and last extension
         */
        std::string base_name(const std::string& path) ;

        /**
         * \brief Gets file path without last extension
         *        (e.g., /a/b/c.Ext => /a/b/c; file.ext1.ext2 => file.ext1).
         * \param path The full path of a file.
         * \return The string of the file path without last extension.
         */
        std::string name_less_extension(const std::string& path);

        /**
         * \brief Gets file path without all extensions
         *        (e.g., /a/b/c.Ext => /a/b/c; file.ext1.ext2 => file).
         * \param path The full path of a file.
         * \return The string of the file path without all extensions.
         */
        std::string name_less_all_extensions(const std::string& path);

        /**
        * \brief Replaces the extension of the given file with 'ext'. If the file name does not
        *        have an extension, the expected new extension is appended.
        * \param path The file name.
        * \param ext The expected new extension.
        * \return The string of the new file name.
        */
        std::string replace_extension(std::string const& path, const std::string& ext);

        /**
        * \brief Gets root part of a path ("/" or "C:"), or an empty string if none found.
        * \param path The path.
        * \return The string representing the root part of the path.
        */
        std::string path_root(const std::string& path);

        /**
        * \brief Test whether the path has a root component.
        * \param path Path to inspect.
        * \return True if the path has a root component.
        */
        bool    is_absolute_path(const std::string& path);

        /**
         * \brief Compute the relative path from 'from' to 'to'.
         * \param from The 'from' directory.
         * \param to The 'to' directory.
         * \return If 'to' is in a subdirectory of 'from' then this function returns the subpath,
         *         otherwise it just returns the file name.
         * \attention The function does \b not automatically resolve paths as the system does, so
         *            be careful to give canonical paths. However, the function interprets slashes
         *            ('/') and backslashes ('\') as if they were equal.
         */
        std::string relative_path(const std::string& from, const std::string& to);

        /**
         * \brief Converts to absolute path (i.e., removes .. and . from a path string).
         * \param path The path string.
         * \return The absolute path.
         */
        std::string absolute_path(const std::string& path);

        /**
         * \brief Converts the path to Windows style, i.e., forward slashes (/) to back slashes (\\).
         * \param path The path string.
         * \return The path in Windows style.
         * \sa convert_to_unix_style(), convert_to_native_style().
         */
        std::string convert_to_windows_style(const std::string& path);

        /**
         * \brief Converts the path to Unix style, i.e., back slashes (\\) to forward slashes (/).
         * \param path The path string.
         * \return The path in Unix style.
         * \sa convert_to_windows_style(), convert_to_native_style().
         */
        std::string convert_to_unix_style(const std::string& path);

        /**
         * \brief Convert a path string such that it uses the current platform's path separators.
         * \param path The path string.
         * \return The path in native style.
         * \sa convert_to_windows_style(), convert_to_unix_style().
         */
        std::string convert_to_native_style(const std::string& path);

        /**
         * \brief Gets the path separator of the current platform.
         * \return The path separator in native style.
         */
        char native_path_separator();

        /**
         * \brief Check whether the path uses only the current platform's path separator.
         * \param path Path to inspect.
         * \return True if all path separators use the platform-native style.
         */
        bool is_native_style(const std::string& path);

        /**
         * \brief Makes a copy of an existing file.
         * \param original The file name of the original file.
         * \param copy The file name of the copy
         * \return true on success.
         */
        bool copy_file(const std::string& original, const std::string& copy);

        /**
         * \brief Checks if a file contains string 'str'.
         * \param filename The string of the file name.
         * \param str The string to be checked.
         * \return true if the file contains the string.
         */
        bool file_contains_string(const std::string& filename, const std::string& str);

        /**
         * \brief Reads the contents of a file into a string.
         * \param filename The string of the file name.
         * \param str The destination string.
         */
        void read_file_to_string(const std::string& filename, std::string& str);

        /**
         * \brief Writes the string into a file.
         * \param str The string.
         * \param filename The string of the file name.
         */
        void write_string_to_file(const std::string& str, const std::string& filename);

    }


} // namespace easy3d


#endif	// EASY3D_UTIL_FILE_SYSTEM_H
