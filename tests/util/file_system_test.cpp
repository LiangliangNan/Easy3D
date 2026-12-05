// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>
#include <easy3d/util/file_system.h>
#include <string>
#include <vector>
using namespace easy3d;
using namespace easy3d::file_system;

namespace {
    bool exists(const std::string& path) { return is_file(path) || is_directory(path); }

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

    // delete_directory() removes the whole subtree
    test::require(delete_directory(root + "/missing"),"delete_directory() on a missing path should report success");
    test::require(delete_directory(root + "/"),"deleting the nested tree failed");
    test::require(!exists(root),"a deleted directory still exists");
}); }
