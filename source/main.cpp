#include "core/console/console.h"
#include "flash/flash.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace fs = std::filesystem;
using namespace sc::flash;

static std::string create_space(int depth) {
    return std::string(static_cast<size_t>(depth) * 2, ' ');
}

enum class DifferItemType {
    None = 0,
    New,
    Removed,
    Changed
};

struct ChangedValueTag {
    std::string name;
    std::variant<std::string, size_t, float> value;
};

// Root item
class DifferItem {
public:
    DifferItem(DifferItemType type = DifferItemType::None) :
        type(type) {}

    virtual ~DifferItem() = default;

public:
    DifferItemType type;
    std::unordered_map<std::string, wk::Unique<DifferItem>> items;

public:
    virtual void serialize(std::ofstream& stream, std::string basepath, int& depth) = 0;
};

class MovieClipDifferItem : public DifferItem {
public:
    using DifferItem::DifferItem;

public:
    std::pair<uint16_t, uint16_t> childrensCount;

public:
    virtual void serialize(std::ofstream& stream, std::string basepath, int& depth) {
        auto& [count1, count2] = childrensCount;
        if (count1 != count2) {
            stream << create_space(depth) << "Children count: " << std::to_string(count2) << " > " << std::to_string(count1) << std::endl;
        }

        for (auto& [name, item] : items) {
            DifferItem& base = *item;
            std::string path = basepath.empty() ? name : basepath + " -> " + name;

            switch (base.type) {
                case DifferItemType::Changed:
                    stream << create_space(depth) << "++ Children: " << path;
                    break;

                case DifferItemType::New:
                    stream << create_space(depth) << "+ Children: " << path;
                    break;

                case DifferItemType::Removed:
                    stream << create_space(depth) << "- Children: " << path;
                    break;
            }

            if (base.type != DifferItemType::None) {
                stream << std::endl;
                depth++;
            }

            base.serialize(stream, path, depth);

            if (base.type != DifferItemType::None) {
                stream << std::endl;
                depth--;
            }
        }
    }
};

class TextFieldDifferItem : public DifferItem {
public:
    using DifferItem::DifferItem;

public:
    std::vector<ChangedValueTag> tags;

public:
    virtual void serialize(std::ofstream& stream, std::string basepath, int& depth) {}
};

class ShapeDifferItem : public DifferItem {
public:
    using DifferItem::DifferItem;

public:
    bool spriteChanged = false;

public:
    virtual void serialize(std::ofstream& stream, std::string basepath, int& depth) {}
};

class SupercellSWFDiffer {
public:
    SupercellSWFDiffer(fs::path file1, fs::path file2) {
        swf1.load(file1);
        swf2.load(file2);
    }

    void create_diff() {
        // Looking for new exports or comparing the new ones
        for (auto& exportName : swf1.exports) {
            auto it = std::find_if(swf2.exports.begin(), swf2.exports.end(), [&exportName](ExportName& other) { return exportName.name == other.name; });

            if (it == swf2.exports.end()) {
                items.try_emplace(exportName.name.string(), DifferItemType::New);
            } else {
                const auto& [item_it, sucess] = items.try_emplace(exportName.name.string(), DifferItemType::None);

                auto& movie1 = swf1.GetDisplayObjectByID(exportName.id);
                auto& movie2 = swf2.GetDisplayObjectByID(it->id);

                if (!movie1.is_movieclip() || !movie2.is_movieclip()) {
                    continue;
                }

                int depth = 1;
                movieclip_diff(item_it->second, (MovieClip&) movie1, (MovieClip&) movie2, depth);
            }
        }

        // Looking for removed exports
        for (auto& exportName : swf2.exports) {
            auto it = std::find_if(swf1.exports.begin(), swf1.exports.end(), [&exportName](ExportName& other) { return exportName.name == other.name; });
            if (it == swf1.exports.end()) {
                items.try_emplace(exportName.name.string(), DifferItemType::Removed);
            }
        }
    }

    void write_diff(fs::path output) {
        std::ofstream file(output);

        for (auto& [name, item] : items) {
            switch (item.type) {
                case DifferItemType::New:
                    file << "+ " << name;
                    break;
                case DifferItemType::Removed:
                    file << "- " << name;
                    break;
                case DifferItemType::Changed:
                    file << "++ " << name;
                    break;
                default:
                    continue;
            }

            file << std::endl;
            int depth = 1;
            item.serialize(file, "", depth);
            file << std::endl;
        }
    }

private:
    void get_childrens(const MovieClip& movie, std::vector<std::string>& childrens) {
        for (auto& children : movie.childrens) {
            if (!children.name.empty()) {
                childrens.push_back(children.name.string());
            }
        }
    }

    void display_object_instance_diff(
        DifferItem& item, const std::string& name, const DisplayObjectInstance& instance1, const DisplayObjectInstance& instance2, int& depth) {
        DisplayObject& obj1 = swf1.GetDisplayObjectByID(instance1.id);
        DisplayObject& obj2 = swf2.GetDisplayObjectByID(instance2.id);

        display_object_instance_diff(item, name, obj1, obj2, depth);
    }

    void display_object_instance_diff(DifferItem& root, const std::string& name, const DisplayObject& obj1, const DisplayObject& obj2, int& depth) {
        if (depth >= 0xFF)
            return;

        if (obj1.is_movieclip() && obj2.is_movieclip()) {
            auto [it, success] = root.items.try_emplace(name, wk::CreateUnique<MovieClipDifferItem>());
            auto& child = static_cast<MovieClipDifferItem&>(*it->second);

            movieclip_diff(child, (MovieClip&) obj1, (MovieClip&) obj2, depth);
        }
    }

    void movieclip_diff(MovieClipDifferItem& root, const MovieClip& movie1, const MovieClip& movie2, int& depth) {
        if (movie1.childrens.size() != movie2.childrens.size()) {
            root.type = DifferItemType::Changed;
            root.childrensCount = {movie1.childrens.size(), movie2.childrens.size()};
        }

        // Looking for new childrens
        for (auto& children1 : movie1.childrens) {
            if (children1.name.empty())
                continue;

            auto it = std::find_if(movie2.childrens.begin(), movie2.childrens.end(), [&children1](const DisplayObjectInstance& other) {
                return other.name == children1.name;
            });

            if (it == movie2.childrens.end()) {
                root.type = DifferItemType::Changed;
                root.items.try_emplace(children1.name.string(), wk::CreateUnique<MovieClipDifferItem>(DifferItemType::New));
            } else {
                depth++;

                // Diffing 2 different objects
                display_object_instance_diff(root, children1.name.string(), children1, *it, depth);
                depth--;
            }
        }

        // Looking for removed childrens
        for (auto& children2 : movie2.childrens) {
            if (children2.name.empty())
                continue;

            auto it = std::find_if(movie1.childrens.begin(), movie1.childrens.end(), [&children2](const DisplayObjectInstance& other) {
                return other.name == children2.name;
            });

            if (it == movie1.childrens.end()) {
                root.items.try_emplace(children2.name.string(), wk::CreateUnique<MovieClipDifferItem>(DifferItemType::Removed));
            }
        }
    }

private:
    std::unordered_map<std::string, MovieClipDifferItem> items;

    SupercellSWF swf1;
    SupercellSWF swf2;
};

int main(int argc, char* argv[]) {
    wk::ArgumentParser parser;
    parser.add_argument("first-file");
    parser.add_argument("second-file");
    parser.add_argument("output").default_value("");

    try {
        parser.parse_args(argc, argv);
        fs::path output = parser.get("output");
        if (output.empty())
            output = "result.txt";

        SupercellSWFDiffer diff(parser.get("first-file"), parser.get("second-file"));
        diff.create_diff();
        diff.write_diff(output);
    } catch (const std::exception& error) {
        std::cout << error.what() << std::endl;
        std::cout << parser << std::endl;
        return 1;
    }

    return 0;
}
