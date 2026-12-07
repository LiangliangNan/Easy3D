// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>

#include <easy3d/util/dialogs/dialogs_common.h>

#include <string>
#include <vector>

using namespace easy3d;

int main() { return test::run("dialog filter strings", [] {
    // a filter lists the patterns it accepts in parentheses, and those are what the dialog uses
    test::require(dialog::detail::filter_patterns("Mesh Files (*.obj *.ply)") == "*.obj *.ply",
                  "the patterns of a labeled filter were not extracted");
    test::require(dialog::detail::filter_patterns("All Files (*.*)") == "*.*",
                  "the patterns of a wildcard filter were not extracted");
    test::require(dialog::detail::filter_patterns("Potree Metadata (metadata.json)") == "metadata.json",
                  "a filter naming a file instead of a glob was not extracted");
    // spaces just inside the parentheses belong to the parentheses, not to the patterns
    test::require(dialog::detail::filter_patterns("Mesh Files ( *.obj *.ply )") == "*.obj *.ply",
                  "spaces around the patterns were not trimmed");
    // a filter without parentheses is its own patterns, and empty parentheses fall back to it
    test::require(dialog::detail::filter_patterns("*.obj") == "*.obj",
                  "a pattern without parentheses was not kept");
    test::require(dialog::detail::filter_patterns("Mesh Files ()") == "Mesh Files ()",
                  "empty parentheses did not fall back to the filter");

    // filter_pairs() keeps each filter once, paired with its own patterns
    const std::vector<dialog::detail::filter_pair> pairs = dialog::detail::filter_pairs(
            {"Mesh Files (*.obj *.ply)", "Point Cloud (*.bin *.xyz)", "All Files (*.*)"});
    test::require(pairs.size() == 3, "the filters were not paired one to one");
    test::require(pairs[0].label == "Mesh Files (*.obj *.ply)" && pairs[0].patterns == "*.obj *.ply",
                  "the first filter was mispaired");
    test::require(pairs[1].patterns == "*.bin *.xyz", "the second filter was mispaired");
    test::require(pairs[2].patterns == "*.*", "the last filter was mispaired");
    test::require(dialog::detail::filter_pairs({}).empty(), "an empty filter list did not stay empty");
});}
