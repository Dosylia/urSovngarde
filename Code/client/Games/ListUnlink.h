#pragma once

/**
 * Unlinking from the game's singly linked lists whose first node is embedded in the list.
 */
namespace ListUnlink
{
/**
 * Take one item out of a game list whose first node is embedded in the list itself, freeing nothing.
 * A node taken out keeps its next pointer, so code walking the list at that node goes on to the right one.
 * The head node cannot move: the second node's contents move into it, and the second node is left unlinked.
 * A walker standing on the head then goes on past the item moved into it, as with the game's own removal.
 *
 * @param arHead The list's embedded first node: any type with `data` and `next`, as GameList::Entry.
 * @param apData The item to take out.
 * @return True when the item was found and taken out.
 */
template <class TNode, class TData> bool Unlink(TNode& arHead, const TData* apData) noexcept
{
    if (!apData)
        return false;

    if (arHead.data == apData)
    {
        if (TNode* pSecond = arHead.next)
        {
            arHead.data = pSecond->data;
            arHead.next = pSecond->next;
        }
        else
            arHead.data = nullptr;
        return true;
    }

    for (TNode* pPrevious = &arHead; pPrevious->next; pPrevious = pPrevious->next)
    {
        if (pPrevious->next->data != apData)
            continue;
        pPrevious->next = pPrevious->next->next;
        return true;
    }
    return false;
}
} // namespace ListUnlink
