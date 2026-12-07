#include <catch2/catch.hpp>

#include <Games/ListUnlink.h>

namespace
{
struct Node
{
    int* data;
    Node* next;
};

int s_a = 1;
int s_b = 2;
int s_c = 3;
} // namespace

TEST_CASE("an item in the middle or at the end is unlinked and its node keeps its next", "[list_unlink]")
{
    Node third{&s_c, nullptr};
    Node second{&s_b, &third};
    Node head{&s_a, &second};

    REQUIRE(ListUnlink::Unlink(head, &s_b));
    REQUIRE(head.data == &s_a);
    REQUIRE(head.next == &third);
    REQUIRE(second.next == &third);

    REQUIRE(ListUnlink::Unlink(head, &s_c));
    REQUIRE(head.next == nullptr);
}

TEST_CASE("the head item takes the second node's place, which is left as it was", "[list_unlink]")
{
    Node third{&s_c, nullptr};
    Node second{&s_b, &third};
    Node head{&s_a, &second};

    REQUIRE(ListUnlink::Unlink(head, &s_a));
    REQUIRE(head.data == &s_b);
    REQUIRE(head.next == &third);
    REQUIRE(second.data == &s_b);
    REQUIRE(second.next == &third);
}

TEST_CASE("the only item leaves an empty list", "[list_unlink]")
{
    Node head{&s_a, nullptr};

    REQUIRE(ListUnlink::Unlink(head, &s_a));
    REQUIRE(head.data == nullptr);
    REQUIRE(head.next == nullptr);
}

TEST_CASE("an item after an empty head is unlinked", "[list_unlink]")
{
    Node third{&s_c, nullptr};
    Node second{&s_b, &third};
    Node head{nullptr, &second};

    REQUIRE(ListUnlink::Unlink(head, &s_c));
    REQUIRE(head.data == nullptr);
    REQUIRE(second.next == nullptr);
}

TEST_CASE("a walker standing on the head goes on past the item moved into it", "[list_unlink]")
{
    Node third{&s_c, nullptr};
    Node second{&s_b, &third};
    Node head{&s_a, &second};
    const Node* pWalker = &head;

    REQUIRE(ListUnlink::Unlink(head, &s_a));
    REQUIRE(pWalker->next == &third);
}

TEST_CASE("an item not in the list, or none, changes nothing", "[list_unlink]")
{
    Node second{&s_b, nullptr};
    Node head{&s_a, &second};

    REQUIRE_FALSE(ListUnlink::Unlink(head, &s_c));
    REQUIRE_FALSE(ListUnlink::Unlink(head, static_cast<int*>(nullptr)));
    REQUIRE(head.data == &s_a);
    REQUIRE(head.next == &second);
}
