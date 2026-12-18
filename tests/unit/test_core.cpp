#include "ichnos/core/command.hpp"
#include "ichnos/core/document.hpp"
#include "ichnos/core/path.hpp"
#include "ichnos/core/types.hpp"
#include "test_framework.hpp"

#include <memory>

using namespace ichnos::core;
using ichnos::test::approx_equal;

TEST_CASE("Color parsing and hex formatting") {
    auto c1 = Color::parse("#ff8040");
    REQUIRE(c1.has_value());
    CHECK(c1->r == 255 && c1->g == 128 && c1->b == 64 && c1->a == 255);
    CHECK(c1->to_hex() == "#ff8040");

    auto c2 = Color::parse("#abc");
    REQUIRE(c2.has_value());
    CHECK(c2->r == 0xaa && c2->g == 0xbb && c2->b == 0xcc);

    auto c3 = Color::parse("rgb(10, 20, 30)");
    REQUIRE(c3.has_value());
    CHECK(c3->r == 10 && c3->g == 20 && c3->b == 30);

    auto c4 = Color::parse("red");
    REQUIRE(c4.has_value());
    CHECK(c4->r == 255 && c4->g == 0 && c4->b == 0);

    auto bad = Color::parse("not_a_color");
    CHECK(!bad.has_value());
}

TEST_CASE("Transform composition and bounds") {
    const Transform t = Transform::translation(10.0, 20.0).multiplied(Transform::scaling(2.0, 3.0));
    const Point p = t.apply({5.0, 4.0});
    CHECK(approx_equal(p.x, 20.0));
    CHECK(approx_equal(p.y, 32.0));

    const Rect r{0.0, 0.0, 10.0, 10.0};
    const Rect b = t.apply_bounds(r);
    CHECK(approx_equal(b.x, 10.0));
    CHECK(approx_equal(b.y, 20.0));
    CHECK(approx_equal(b.width, 20.0));
    CHECK(approx_equal(b.height, 30.0));

    const Transform rot = Transform::rotation_around(37.0, 15.0, 25.0).multiplied(t);
    const Point p2 = rot.apply({12.0, -4.0});
    const Point back = rot.inverted().apply(p2);
    CHECK(approx_equal(back.x, 12.0, 1e-6));
    CHECK(approx_equal(back.y, -4.0, 1e-6));
}

TEST_CASE("PathData SVG d parsing and serialization") {
    auto path = PathData::from_svg_d("M 10 20 l 30 0 v 40 h -30 z");
    REQUIRE(path.has_value());
    CHECK(path->segments().size() == 5);
    CHECK(path->node_count() == 4);

    const Rect bb = path->bounding_box();
    CHECK(approx_equal(bb.x, 10.0));
    CHECK(approx_equal(bb.y, 20.0));
    CHECK(approx_equal(bb.width, 30.0));
    CHECK(approx_equal(bb.height, 40.0));

    CHECK(path->to_svg_d(2) == "M10 20 L40 20 L40 60 L10 60 Z");
}

TEST_CASE("PathData cubic, smooth cubic, quadratic, and arc commands") {
    auto path = PathData::from_svg_d("M0 0 C10 0 20 10 20 20 S30 40 40 40 Q50 50 60 40 T80 40");
    REQUIRE(path.has_value());
    CHECK(path->segments().size() == 5);

    auto arc_path = PathData::from_svg_d("M 10 50 A 20 20 0 0 1 50 50");
    REQUIRE(arc_path.has_value());
    CHECK(arc_path->segments().size() >= 2);

    auto bad = PathData::from_svg_d("M 10");
    CHECK(!bad.has_value());
}

TEST_CASE("Document object management and CommandHistory undo/redo") {
    Document doc;
    CommandHistory history;

    SceneObject rect;
    rect.name = "box";
    rect.geometry = RectGeometry{10.0, 20.0, 100.0, 50.0, 4.0, 4.0};
    rect.style.fill = Color{255, 0, 0, 255};

    auto add_cmd = std::make_unique<AddObjectCommand>(rect);
    const ObjectId box_id_placeholder{};
    (void)box_id_placeholder;
    REQUIRE(history.execute(doc, std::move(add_cmd)).has_value());
    CHECK(doc.object_count() == 2);  // root + box

    const auto& root_children = std::get<GroupGeometry>(doc.find_object(doc.root_id())->geometry).children;
    REQUIRE(root_children.size() == 1);
    const ObjectId box_id = root_children[0];

    Style new_style = doc.find_object(box_id)->style;
    new_style.fill = Color{0, 255, 0, 255};
    REQUIRE(history.execute(doc, std::make_unique<ModifyStyleCommand>(box_id, new_style)).has_value());
    CHECK(std::get<Color>(doc.find_object(box_id)->style.fill) == (Color{0, 255, 0, 255}));

    REQUIRE(history.execute(doc, std::make_unique<DeleteObjectCommand>(box_id)).has_value());
    CHECK(doc.object_count() == 1);
    CHECK(doc.find_object(box_id) == nullptr);

    // Undo delete -> restores box with green fill
    REQUIRE(history.undo(doc).has_value());
    CHECK(doc.object_count() == 2);
    REQUIRE(doc.find_object(box_id) != nullptr);
    CHECK(std::get<Color>(doc.find_object(box_id)->style.fill) == (Color{0, 255, 0, 255}));

    // Undo style -> restores red fill
    REQUIRE(history.undo(doc).has_value());
    CHECK(std::get<Color>(doc.find_object(box_id)->style.fill) == (Color{255, 0, 0, 255}));

    // Undo add -> empty document
    REQUIRE(history.undo(doc).has_value());
    CHECK(doc.object_count() == 1);
    CHECK(!history.can_undo());

    // Redo all
    REQUIRE(history.redo(doc).has_value());
    REQUIRE(history.redo(doc).has_value());
    CHECK(std::get<Color>(doc.find_object(box_id)->style.fill) == (Color{0, 255, 0, 255}));

    // Z-order reordering
    SceneObject second;
    second.name = "top";
    second.geometry = EllipseGeometry{10.0, 10.0, 5.0, 5.0};
    auto second_id = doc.add_object(std::move(second));
    REQUIRE(second_id.has_value());
    REQUIRE(doc.reorder_object(box_id, true).has_value());
    const auto& children_after =
        std::get<GroupGeometry>(doc.find_object(doc.root_id())->geometry).children;
    CHECK(children_after.back() == box_id);
}

TEST_CASE("CommandHistory coalesces same-key edits into one undoable step") {
    Document doc;
    CommandHistory history;

    SceneObject rect;
    rect.name = "box";
    rect.geometry = RectGeometry{0.0, 0.0, 10.0, 10.0, 0.0, 0.0};
    rect.style.opacity = 1.0;
    REQUIRE(history.execute(doc, std::make_unique<AddObjectCommand>(std::move(rect))).has_value());
    const ObjectId id =
        std::get<GroupGeometry>(doc.find_object(doc.root_id())->geometry).children[0];
    const std::size_t size_after_add = history.size();

    // Simulate a slider drag: three opacity edits sharing one key.
    for (const double op : {0.3, 0.6, 0.9}) {
        Style st = doc.find_object(id)->style;
        st.opacity = op;
        REQUIRE(history.execute_coalesced(doc,
                                          std::make_unique<ModifyStyleCommand>(id, st),
                                          "opacity")
                    .has_value());
    }
    // The three edits collapsed into a single command.
    CHECK(history.size() == size_after_add + 1);
    CHECK(doc.find_object(id)->style.opacity == 0.9);

    // One undo returns to the pre-drag state (the coalesced command stays
    // redoable, so size() is unchanged by undo).
    REQUIRE(history.undo(doc).has_value());
    CHECK(doc.find_object(id)->style.opacity == 1.0);
    CHECK(history.can_redo());
    REQUIRE(history.redo(doc).has_value());
    CHECK(doc.find_object(id)->style.opacity == 0.9);
    REQUIRE(history.undo(doc).has_value());  // back to pre-drag for the next section

    // A non-coalesced command in between blocks merging with a later same-key
    // edit, so an unrelated command is never undone.
    Style green = doc.find_object(id)->style;
    green.fill = Color{0, 255, 0, 255};
    REQUIRE(history.execute(doc, std::make_unique<ModifyStyleCommand>(id, green)).has_value());
    const std::size_t size_before = history.size();
    Style st2 = doc.find_object(id)->style;
    st2.opacity = 0.5;
    REQUIRE(history.execute_coalesced(doc, std::make_unique<ModifyStyleCommand>(id, st2), "opacity")
                .has_value());
    CHECK(history.size() == size_before + 1);  // not merged with the fill command
    REQUIRE(history.undo(doc).has_value());
    CHECK(doc.find_object(id)->style.opacity == 1.0);  // the opacity edit undoes on its own
    CHECK(std::get<Color>(doc.find_object(id)->style.fill) == (Color{0, 255, 0, 255}));
}

int main() {
    return ichnos::test::run_all();
}

TEST_CASE("SetFlagsCommand toggles visibility and lock and undoes") {
    Document doc;
    doc.set_dimensions(100.0, 100.0, {0.0, 0.0, 100.0, 100.0});
    SceneObject obj;
    obj.name = "flag_target";
    obj.geometry = RectGeometry{10.0, 10.0, 20.0, 20.0};
    auto add = doc.add_object(obj);
    REQUIRE(add.has_value());
    CommandHistory history;

    CHECK(history.execute(doc, std::make_unique<SetFlagsCommand>(*add, false, true)));
    const auto* after = doc.find_object(*add);
    REQUIRE(after != nullptr);
    CHECK(!after->visible);
    CHECK(after->locked);

    CHECK(history.undo(doc));
    const auto* back = doc.find_object(*add);
    REQUIRE(back != nullptr);
    CHECK(back->visible);
    CHECK(!back->locked);

    CHECK(history.redo(doc));
    const auto* again = doc.find_object(*add);
    REQUIRE(again != nullptr);
    CHECK(!again->visible);
    CHECK(again->locked);
}
