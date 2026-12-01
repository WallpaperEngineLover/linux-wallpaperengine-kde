#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <functional>
#include <string>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include "WallpaperEngine/Data/Model/DynamicValue.h"
#include "WallpaperEngine/Data/Model/UserSetting.h"

using WallpaperEngine::Data::Model::DynamicValue;

TEST_CASE ("A listener may remove itself while its value propagates") {
    DynamicValue source (1.0f);
    std::function<void ()> remove;
    int first = 0;
    int second = 0;

    remove = source.listen ([&] (const DynamicValue&, DynamicValue::UpdateSource) {
	first++;
	remove ();
    });
    source.listen ([&] (const DynamicValue&, DynamicValue::UpdateSource) { second++; });

    source.update (2.0f, DynamicValue::Script);
    source.update (3.0f, DynamicValue::Script);

    CHECK (first == 1);
    CHECK (second == 2);
}

TEST_CASE ("A connected value stops following once it is gone") {
    DynamicValue source (1.0f);

    {
	DynamicValue follower (0.0f);

	follower.connect (&source);
	CHECK_THAT (follower.getFloat (), Catch::Matchers::WithinULP (1.0f, 0));
    }

    source.update (5.0f, DynamicValue::User);
    CHECK_THAT (source.getFloat (), Catch::Matchers::WithinULP (5.0f, 0));
}

TEST_CASE ("A value prints in the form of its type") {
    CHECK (DynamicValue (2.5f).toString () == "2.500000");
    CHECK (DynamicValue (7).toString () == "7");
    CHECK (DynamicValue (true).toString () == "1");
    CHECK (DynamicValue (std::string ("text")).toString () == "text");
    CHECK (DynamicValue (glm::vec2 (1.0f, 2.0f)).toString () == "1.000000, 2.000000");
    CHECK (DynamicValue (glm::vec3 (1.0f, 2.0f, 3.0f)).toString () == "1.000000, 2.000000, 3.000000");
    CHECK (DynamicValue (glm::vec4 (1.0f, 2.0f, 3.0f, 4.0f)).toString () == "1.000000, 2.000000, 3.000000, 4.000000");
    CHECK (DynamicValue ().toString ().starts_with ("Unknown conversion"));
}

TEST_CASE ("A string update replaces the numbers and reaches the listeners") {
    DynamicValue value (3.0f);
    std::string seen;

    value.listen ([&] (const DynamicValue& changed, DynamicValue::UpdateSource) { seen = changed.getString (); });
    value.update (std::string ("hello"), DynamicValue::User);

    CHECK (value.getType () == DynamicValue::String);
    CHECK (value.getString () == "hello");
    CHECK (seen == "hello");
}

TEST_CASE ("A connected value follows its source, a null source leaves it alone until it changes") {
    DynamicValue empty;
    DynamicValue follower (4.0f);

    follower.connect (&empty);

    CHECK (follower.getType () == DynamicValue::Float);
    CHECK (follower.getFloat () == 4.0f);

    empty.update (9.0f, DynamicValue::Script);

    CHECK (follower.getFloat () == 9.0f);

    empty.update (DynamicValue::Script);

    CHECK (follower.getType () == DynamicValue::Null);
}

TEST_CASE ("A number bound to a bool property keeps its own value like live WE") {
    DynamicValue flag (false);
    DynamicValue alpha (0.35f);
    DynamicValue count (3);

    alpha.connect (&flag);
    count.connect (&flag);

    CHECK (alpha.getType () == DynamicValue::Float);
    CHECK (alpha.getFloat () == 0.35f);

    flag.update (true, DynamicValue::Script);

    CHECK (alpha.getType () == DynamicValue::Float);
    CHECK (alpha.getFloat () == 0.35f);
    CHECK (count.getType () == DynamicValue::Int);
    CHECK (count.getInt () == 3);

    DynamicValue slider (0.5f);

    alpha.connect (&slider);
    slider.update (0.8f, DynamicValue::Script);

    CHECK (alpha.getFloat () == 0.8f);
}

TEST_CASE ("Disconnecting stops a value from following") {
    DynamicValue source (1.0f);
    DynamicValue follower (0.0f);

    follower.connect (&source);
    CHECK (follower.getFloat () == 1.0f);

    follower.disconnect ();
    source.update (8.0f, DynamicValue::Script);

    CHECK (follower.getFloat () == 1.0f);

    follower.disconnect ();
}
