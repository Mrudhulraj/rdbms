## Project 3 Report


### 1. Basic information
 - Team #: 6
 - Github Repo Link: https://github.com/Mrudhulraj/cs222p-spring26-mrudhulra
 - Student 1 UCI NetID: mrudhuln
 - Student 1 Name: Mrudhulraj Natarajan
 - Student 2 UCI NetID (if applicable):
 - Student 2 Name (if applicable):


### 2. Meta-data page in an index file
- Show your meta-data page of an index design if you have any. 

  - Page 0 is a metadata page that stores the root page number (an `int`) at the beginning of the page. The rest of the page is unused.



### 3. Index Entry Format
- Show your index entry design (structure). 

  - entries on internal nodes:  
    - Stored as: `[left_child_page:int][key][right_child_page:int]` in the data region.
    - A slot entry tracks the key’s offset/length; `rid_num` is unused for internal nodes.
  
  - entries on leaf nodes:
    - Stored as: `[key][RID1][RID2]...[RIDn]` in the data region.
    - A slot entry tracks the key’s offset/length and `rid_num` stores the number of RIDs for that key (duplicate key support within a page).



### 4. Page Format
- Show your internal-page (non-leaf node) design.

  - Data region grows from the start of the page.
  - Slot directory grows from the end of the page (each slot is `{offset, len, rid_num}`).
  - Metadata (TREE_NODE_SIZE ints) stored at the very end of the page, after the slot directory.
  - Important metadata fields: `NODE_TYPE`, `PARENT`, `PRE`, `NEXT`, `SLOT_NUM`, `DATA_OFFSET`, `INFO_OFFSET`.



- Show your leaf-page (leaf node) design.

  - Same physical layout as internal pages: data from front, slot directory from end, metadata at tail.
  - Leaf metadata includes `PRE` and `NEXT` pointers for the leaf chain.
  - Each slot points to a key followed by a list of RIDs (for duplicates).



### 5. Describe the following operation logic.
- Split

  - Leaf split: split the leaf into two roughly equal halves (based on slot count). The new leaf gets the higher half of key+RID data. The first key of the new leaf is promoted to the parent. Leaf `NEXT` pointer is updated.
  - Internal node split: insert the incoming child key first, then split around the middle key. The middle key is promoted to the parent. Left and right halves become two internal nodes.



- Rotation (if applicable)

  - Not implemented (no redistribution/rotation logic in current IX implementation).



- Merge/non-lazy deletion (if applicable)

  - Not implemented (delete removes RID entries but does not merge/redistribute nodes).



- Duplicate key span in a page

  - Supported by storing multiple RIDs inline after a single key and increasing the slot’s `rid_num`.



- Duplicate key span multiple pages (if applicable)

  - Not implemented. The current implementation does not link duplicate keys across leaf pages.



### 6. Implementation Detail
- Have you added your own module or source file (.cc or .h)? 
  Clearly list the changes on files and CMakeLists.txt, if any.

  - No new modules. Changes are limited to existing IX implementation (`src/ix/ix.cc`). No CMakeLists.txt changes.



- Other implementation details:

  - Root page number is stored in the metadata page (page 0).
  - Leaf pages use `PRE/NEXT` pointers for sequential scans.



### 7. Member contribution (for team of two)
- Explain how you distribute the workload in team.

  - N/A (single contributor).



### 8. Other (optional)
- Freely use this section to tell us about things that are related to the project 3, but not related to the other sections (optional)



- Feedback on the project to help improve the project. (optional)
