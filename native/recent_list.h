#pragma once
#include <cstdint>
// The game keeps every node of the street net in one list, some thousands of them. While it looks for a way it turns the
// start and the goal into nodes and back: each time it removes one element and appends its successor. The original remove
// (History 0x6bce20) starts at the front and always runs through the whole list.
//
// An element stands in this list once: it enters when it is made and leaves when it is replaced or destroyed. This module
// looks from the end, where the elements of the last searches stand. Same element, same order of the others
// (docs/CORE-PERFORMANCE.md).
namespace RecentList {
struct Node{Node* next;Node* previous;uintptr_t value;};
struct List{Node* head;uint32_t size;};
inline uintptr_t release=0;  // the game's operator delete
inline Node* Find(const List& list,uintptr_t value){
 for(Node* n=list.head->previous;n!=list.head;n=n->previous)if(n->value==value)return n;
 return nullptr;
}
inline void __fastcall Remove(List* list,void*,const uintptr_t* value){
 Node* const n=Find(*list,*value);if(!n)return;
 n->previous->next=n->next;n->next->previous=n->previous;--list->size;
 reinterpret_cast<void(__cdecl*)(void*)>(release)(n);
}
}
