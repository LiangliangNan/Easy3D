// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>
#include <easy3d/util/file_system.h>
#include <algorithm>
#include <fstream>
#include <string>
#include <vector>
#ifndef _WIN32
#include <unistd.h> // for symlink(); creating one needs privileges on Windows, so that case is untested here
#endif
using namespace easy3d;
using namespace easy3d::file_system;

namespace {
    bool exists(const std::string& path) { return is_file(path) || is_directory(path); }

    // directory listings come in readdir order, which is not specified
    bool contains(const std::vector<std::string>& names, const std::string& name) {
        return std::find(names.begin(), names.end(), name) != names.end();
    }

    void write_file(const std::string& path, const std::string& data) {
        write_string_to_file(data, path);
        test::require(is_file(path), "could not write a test file");
        test::require(file_size(path) == static_cast<std::ifstream::pos_type>(data.size()),
                      "a written file has an unexpected size");
    }
}

int main() { return test::run("file_system deletion and directory queries",[] {
    const std::string root = "file_system_test_data";
    const std::string nested = root + "/sub/deeper";
    delete_directory(root); // leftovers of an interrupted run

    // an empty path names nothing
    test::require(!is_file("") && !is_directory(""),"an empty path must be neither a file nor a directory");
    test::require(!create_directory(""),"an empty path must not be reported as a directory");
    test::require(!is_directory(root),"the test directory must not exist yet");

    // join_path(): exactly one separator, whatever the directory path looks like
    test::require(join_path("dir", "file.txt") == "dir/file.txt","join_path() did not add a separator");
    test::require(join_path("dir/", "file.txt") == "dir/file.txt","join_path() repeated a trailing separator");
    test::require(join_path("dir\\", "file.txt") == "dir\\file.txt","join_path() did not reuse a trailing backslash");
    test::require(join_path("", "file.txt") == "file.txt","join_path() prefixed a separator to an entry given without a directory");

    // append_path(): the separator of this platform, and the entry follows it
    const std::string sep(1, native_path_separator());
    const std::string foreign(1, native_path_separator() == '/' ? '\\' : '/');
    test::require(append_path("dir", "file.txt") == "dir" + sep + "file.txt",
                  "append_path() did not add the platform separator");
    test::require(append_path("dir" + sep, "file.txt") == "dir" + sep + "file.txt",
                  "append_path() repeated a trailing separator");
    test::require(append_path("", "file.txt") == "file.txt",
                  "append_path() prefixed a separator to an entry given without a directory");
    test::require(append_path("dir", "a" + foreign + "b.txt") ==
                              "dir" + sep + "a" + sep + "b.txt",
                  "append_path() did not rewrite a foreign separator inside the entry");

    // a relative path resolves against the working directory, and missing parents are created
    test::require(create_directory(nested),"creating a nested relative directory failed");
    test::require(is_directory(root) && is_directory(root + "/sub") && is_directory(nested),"a parent directory was not created");
    test::require(create_directory(root),"creating an existing directory should succeed");

    // an absolute path names the same directory
    const std::string absolute = absolute_path(root);
    test::require(is_absolute_path(absolute) && is_directory(absolute),"absolute_path() did not resolve the test directory");

    // a file in the way of a parent directory fails instead of recursing forever
    write_file(root + "/blocker.txt", "x");
    test::require(!create_directory(root + "/blocker.txt/sub"),"a directory must not be created below a file");

    // delete_file()
    write_file(nested + "/a.txt", "abc");
    test::require(!delete_file(root + "/missing.txt"),"deleting a missing file should fail");
    test::require(delete_file(nested + "/a.txt"),"deleting a file failed");
    test::require(!is_file(nested + "/a.txt"),"a deleted file still exists");

    // paths that are not directories are left alone and reported as nothing to delete
    test::require(delete_contents(root + "/blocker.txt"),"delete_contents() on a file should report success");
    test::require(is_file(root + "/blocker.txt"),"delete_contents() must not delete a file");
    test::require(delete_directory(root + "/blocker.txt"),"delete_directory() on a file should report success");
    test::require(is_file(root + "/blocker.txt"),"delete_directory() must not delete a file");

    // delete_contents() removes nested contents but keeps the directory itself (also with a trailing separator)
    write_file(nested + "/b.txt", "b");
    std::vector<std::string> entries;
    get_directory_entries(root, entries, true);
    test::require(entries.size() == 4,"a recursive listing should report both files and both directories");
    test::require(delete_contents(root + "/"),"delete_contents() failed");
    test::require(is_directory(root),"delete_contents() must keep the directory itself");
    get_directory_entries(root, entries, true);
    test::require(entries.empty(),"delete_contents() left entries behind");
    test::require(delete_contents(root + "/missing"),"delete_contents() on a missing path should report success");

    // the directory queries return simple names and replace a previous result
    test::require(create_directory(nested),"recreating the nested directory failed");
    write_file(nested + "/c.txt", "c");
    write_file(root + "/root.txt", "r");
    std::vector<std::string> subs{"stale"}, files{"stale"};
    get_sub_directories(root, subs, false);
    test::require(subs.size() == 1 && subs[0] == "sub","get_sub_directories() must return simple names only");
    get_files(root, files, false);
    test::require(files.size() == 1 && files[0] == "root.txt","get_files() must return simple names only");

    // a trailing separator on the directory names the same directory and must not produce "dir//entry" lookups
    get_sub_directories(root + "/", subs, true);
    test::require(subs.size() == 2 && contains(subs, "sub") && contains(subs, "sub/deeper"),
                  "a trailing separator broke the recursive subdirectory query");
    get_files(root + "/", files, true);
    test::require(files.size() == 2 && contains(files, "root.txt") && contains(files, "sub/deeper/c.txt"),
                  "a trailing separator broke the recursive file query");

    // deleting a link removes the link and leaves the directory it points to untouched
#ifndef _WIN32
    {
        const std::string target = root + "/target";
        const std::string link = root + "/link";
        test::require(create_directory(target),"could not create a directory to link to");
        write_file(target + "/keep.txt", "keep");
        // the link target is absolute, otherwise it would resolve relative to the link's own directory
        test::require(::symlink(absolute_path(target).c_str(), link.c_str()) == 0,"could not create a symbolic link");
        test::require(is_directory(link),"is_directory() should follow a link to a directory");

        test::require(delete_directory(link),"delete_directory() failed on a symbolic link");
        test::require(!exists(link),"the symbolic link was not removed");
        test::require(is_file(target + "/keep.txt"),"deleting a symbolic link deleted the contents of its target");

        // also when the path carries a trailing separator
        test::require(::symlink(absolute_path(target).c_str(), link.c_str()) == 0,"could not recreate the symbolic link");
        test::require(delete_directory(link + "/"),"delete_directory() failed on a link with a trailing separator");
        test::require(!exists(link),"a trailing separator left the symbolic link behind");
        test::require(is_file(target + "/keep.txt"),"a trailing separator made delete_directory() follow the link");

        // and when the link is an entry of a directory whose contents are deleted
        const std::string nested_link = root + "/sub/link";
        test::require(::symlink(absolute_path(target).c_str(), nested_link.c_str()) == 0,"could not create the nested symbolic link");
        test::require(delete_contents(root + "/sub"),"delete_contents() failed on a directory holding a link");
        test::require(is_file(target + "/keep.txt"),"delete_contents() followed a symbolic link");
        test::require(!exists(nested_link),"delete_contents() left a symbolic link behind");

        // delete_contents() on the link itself deletes nothing: it is not the directory it names
        test::require(::symlink(absolute_path(target).c_str(), link.c_str()) == 0,"could not recreate the symbolic link");
        test::require(delete_contents(link),"delete_contents() on a link should report success");
        test::require(is_file(target + "/keep.txt"),"delete_contents() followed a link");
        test::require(delete_directory(link),"could not remove the symbolic link");
    }
#endif

    // A failed read must leave the destination untouched: tellg() reports -1 for a path whose
    // size is unknown, and resizing by it used to ask for an impossible allocation.
    std::string content = "unchanged";
    read_file_to_string(root + "/does-not-exist.txt", content);
    test::require(content == "unchanged","read_file_to_string() modified its output for a missing file");
    write_file(root + "/empty.txt", "");
    read_file_to_string(root + "/empty.txt", content);
    test::require(content.empty(),"read_file_to_string() did not clear its output for an empty file");

    // copy_file() reports an unusable destination, and copies bytes instead of re-writing lines
    write_file(root + "/source.bin", std::string("a\0b\nc", 5));
    test::require(!copy_file(root + "/source.bin", root + "/missing-dir/copy.bin"),
                  "copy_file() reported success for a destination in a missing directory");
    test::require(copy_file(root + "/source.bin", root + "/copy.bin"),"copy_file() failed on a writable destination");
    std::string copied;
    read_file_to_string(root + "/copy.bin", copied);
    test::require(copied == std::string("a\0b\nc", 5),"copy_file() did not copy the bytes verbatim");

    test::require(!current_working_directory().empty(),"current_working_directory() returned nothing");

    // delete_directory() removes the whole subtree
    test::require(delete_directory(root + "/missing"),"delete_directory() on a missing path should report success");
    test::require(delete_directory(root + "/"),"deleting the nested tree failed");
    test::require(!exists(root),"a deleted directory still exists");
}); }
