# B+ Tree Index Manager - Complete Function Guide (Updated)

## Overview
This document explains all functions in the B+ Tree Index implementation (`src/ix/ix.cc`, `src/include/ix.h`) and their relationships. The code implements a B+ Tree data structure where:
- **Internal nodes** store routing keys and child pointers
- **Leaf nodes** store key-value pairs (keys map to lists of RIDs)
- **Leaves are linked** in a doubly-linked list for range scans

**Update**: Code structure has been refactored with:
- Static utility classes (`Tool`, `Node`, `Leaf`) with proper encapsulation
- Enhanced header file organization with method signatures
- Improved enumeration for node types (ROOT, NODE, LEAF)
- Additional helper methods in classes

---

## Core Architecture

### Main Classes (Updated Organization)

#### 1. **IndexManager** - Public API for index operations
   - Singleton pattern for database-wide access
   - Methods: `createFile`, `destroyFile`, `openFile`, `closeFile`, `insertEntry`, `deleteEntry`, `scan`, `printBTree`

#### 2. **IXFileHandle** - File I/O wrapper for index pages
   - Manages file handle and root page tracking
   - Counters: `ixReadPageCounter`, `ixWritePageCounter`, `ixAppendPageCounter`
   - Root page buffer: `char* rootPage`

#### 3. **IX_ScanIterator** - Range scan iterator with public state
   - Public members: `low`, `high`, `page`, `lowInclusive`, `highInclusive`
   - Public members: `pageNum`, `slotNum`, `ridNum`, `curCount`, `curRIDNum`
   - State management: `fileHandle`, `attr`
   - Methods: `init`, `getNextEntry`, `close`, `moveToLeft`, `moveToNext`, `inRange`

#### 4. **Tool** (static utilities) - Key comparison and memory operations
   - Key operations: `compare`, `search`, `getSlot`, `getKey`, `writeSlot`
   - Memory ops: `moveBack`, `updateSlot`, `shiftEntry`, `writeInfo`, `appendSlot`
   - Metadata: `updateInfo`
   - Bit operations: `isNull`, `setNull`
   - Tuple utilities: `buildNullBytes`, `mergeTwoTuple`

#### 5. **Node** (static utilities) - Internal node operations
   - Navigation: `searchPage`, `isNode`
   - Insertion: `insertEntry`, `insertKey`, `appendKey`
   - Deletion: `deleteEntry`, `removeKey`
   - Structure: `createNode`, `split`, `haveSpace`, `getInfo`
   - Debug: `print`

#### 6. **Leaf** (static utilities) - Leaf node operations
   - Entry management: `insertEntry`, `deleteEntry`, `appendToKey`
   - Structure: `createLeaf`, `split`, `getInfo`, `haveSpace`
   - Comparison: `equal` (for RID matching)
   - Debug: `print`

### Data Structures (Updated)
```cpp
#define NULL_NODE -1
#define Slot_Size sizeof(Slot)

struct Slot {
    short offset;      // Position in page where key data starts
    short len;         // Key length in bytes
    short rid_num;     // Number of RIDs stored for this key
};

struct keyEntry {
    int left;          // Left child pointer (internal nodes)
    char *key;         // Key data buffer (allocated dynamically)
    int right;         // Right child pointer (internal nodes)
    
    // Constructors
    keyEntry();
    keyEntry(int left, char *key, int right);
};

// Standard RID (from RBFM)
struct RID {
    int pageNum;       // Record's page number
    int slotNum;       // Record's slot number
};

// Node type enumeration
enum {
    ROOT,    // Root node (special internal node)
    NODE,    // Internal node (routing node)
    LEAF     // Leaf node (data node)
};

// Metadata indices in info array
enum {
    NODE_TYPE = PAGE_INFO_NUM,
    PARENT,
    PRE,
    NEXT,
    TREE_NODE_SIZE
};
```

---

## Function Hierarchy & Call Graph

### Level 0: Public API (IndexManager)

#### `RC createFile(const std::string &fileName)`
- **Purpose**: Create a new empty index file
- **Calls**: `PagedFileManager::instance().createFile()`
- **Called By**: User application
- **Parameters**: Index filename
- **Returns**: 0 on success, -1 on error

#### `RC destroyFile(const std::string &fileName)`
- **Purpose**: Delete an index file from disk
- **Calls**: `PagedFileManager::instance().destroyFile()`
- **Called By**: User application

#### `RC openFile(const std::string &fileName, IXFileHandle &ixFileHandle)`
- **Purpose**: Open an index file for operations
- **Calls**: `PagedFileManager::instance().openFile()`
- **Called By**: User application
- **Sets**: `ixFileHandle.fileHandle`

#### `RC closeFile(IXFileHandle &ixFileHandle)`
- **Purpose**: Close an open index file
- **Calls**: `PagedFileManager::instance().closeFile()`
- **Called By**: User application

#### `RC insertEntry(IXFileHandle &ixFileHandle, const Attribute &attribute, const void* key, const RID &rid)`
- **Purpose**: Insert a key-RID pair into the index
- **Calls**: `Node::insertEntry()` (recursively inserts into tree)
- **Called By**: User application
- **Key Logic**:
  1. Get root page number from file handle
  2. If root is -1 (first insertion), initialize tree with leaf root
  3. Otherwise, recursively insert into existing tree
  4. Handles tree growth (splits) automatically

#### `RC deleteEntry(IXFileHandle &ixFileHandle, const Attribute &attribute, const void* key, const RID &rid)`
- **Purpose**: Remove a key-RID pair from the index
- **Calls**: `Node::deleteEntry()` (recursively traverses to leaf)
- **Called By**: User application

#### `RC scan(IXFileHandle &ixFileHandle, const Attribute &attribute, const void *lowKey, const void *highKey, bool lowKeyInclusive, bool highKeyInclusive, IX_ScanIterator &ix_ScanIterator)`
- **Purpose**: Initialize a range scan
- **Calls**: `IX_ScanIterator::init()`
- **Called By**: User application
- **Parameters**: Low/high bounds (can be NULL for unbounded)

#### `RC printBTree(IXFileHandle &ixFileHandle, const Attribute &attribute, std::ostream &out) const`
- **Purpose**: Debug function - print tree structure as JSON
- **Calls**: `Node::print()` (recursively walks tree)
- **Called By**: Testing/debugging

---

### Level 1: File Handle Management (IXFileHandle)

#### Constructor `IXFileHandle()`
- **Purpose**: Initialize file handle structure
- **Allocates**: Root page buffer (`rootPage`)

#### Destructor `~IXFileHandle()`
- **Purpose**: Clean up resources
- **Calls**: `PagedFileManager::instance().closeFile()` (if open)
- **Frees**: `rootPage`

#### `int getBTreeRoot()`
- **Purpose**: Get current root page number
- **Logic**:
  1. Read page 0 (metadata page)
  2. Extract root page number from first 4 bytes
  3. Return -1 if no pages exist
- **Used By**: All tree operations to find starting point

#### `void setBTreeRoot(unsigned num)`
- **Purpose**: Update root page number
- **Logic**:
  1. Write new root number to page 0
  2. Flush to disk
- **Used By**: After tree grows (when root splits)

#### `RC readPage(PageNum pageNum, void *data)`
- **Purpose**: Read a page from disk
- **Calls**: `fileHandle.readPage()`
- **Wrapper**: Adds zero-initialization

#### `RC writePage(PageNum pageNum, const void *data)`
- **Purpose**: Write a page to disk
- **Calls**: `fileHandle.writePage()`

#### `RC appendPage(const void *data)`
- **Purpose**: Append a new page to end of file
- **Calls**: `fileHandle.appendPage()`
- **Returns**: New page number

---

### Level 2: Recursive Tree Operations (Node)

#### `RC insertEntry(IXFileHandle &ixFileHandle, int pageNum, const Attribute &attr, keyEntry &entry, RID &rid, keyEntry *child)`
- **Purpose**: Recursively insert a key-RID pair into tree
- **Logic Flow**:
  ```
  insertEntry(root, key, rid)
    ├─ If page is INTERNAL NODE:
    │  └─ Find child page via searchPage()
    │     └─ Recursively call insertEntry() on child
    │        └─ If child returns a split (child->left != -1):
    │           └─ Insert the split key into current node
    │              └─ If current node is full → split and propagate
    │              └─ If current node is root → grow tree (new root)
    │
    └─ If page is LEAF NODE:
       ├─ If space available:
       │  └─ Call Leaf::insertEntry() (in-place insert)
       │  └─ Set child->left = -1 (no split)
       │
       └─ Else (no space):
          └─ Split leaf page (Leaf::split())
          ├─ Create new leaf and determine which page gets new entry
          ├─ If parent is root → create new root
          └─ Return split info in child (left, key, right)
  ```
- **Called By**: `IndexManager::insertEntry()` (initial call)
- **Calls**: 
  - `Node::searchPage()` - Find child for internal nodes
  - `Leaf::insertEntry()` - Insert into leaf
  - `Node::split()` - Split internal node
  - `Leaf::split()` - Split leaf node

#### `int searchPage(char *pageData, const Attribute &attr, char *key)`
- **Purpose**: Find which child page a key should go to
- **Logic**:
  1. Binary search through keys in internal node
  2. Return left-child pointer of appropriate slot
  3. If key > all keys, return rightmost child
- **Returns**: Child page number
- **Called By**: `Node::insertEntry()`, `Node::deleteEntry()`, `IX_ScanIterator::moveToLeft()`

#### `RC deleteEntry(IXFileHandle &ixFileHandle, int paPageNum, int pageNum, const Attribute &attr, keyEntry &entry, RID &rid, keyEntry *child)`
- **Purpose**: Recursively delete a key-RID pair from tree
- **Logic**:
  1. Traverse to leaf containing the key
  2. Call `Leaf::deleteEntry()` to remove from leaf
  3. Handle tree shrinking if needed
- **Called By**: `IndexManager::deleteEntry()`
- **Calls**:
  - `Node::searchPage()` - Find path to leaf
  - `Leaf::deleteEntry()` - Remove from leaf

#### `void split(char *data, char *newData, int pageNum, IXFileHandle &ixFileHandle, const Attribute &attr)`
- **Purpose**: Split a full internal node into two
- **Logic**:
  ```
  Original node: [child0][key1][child1][key2][child2]...[keyN][childN]
  
  Split at middle:
  Left:  [child0][key1][child1]...[keyM][childM]
  Right: [childM+1][keyM+2][childM+2]...[keyN][childN]
  
  Promoted: keyM+1 (goes to parent)
  ```
- **Prerequisite**: `Node::haveSpace()` already returned false
- **Called By**: `Node::insertEntry()` when internal node is full

#### `void insertKey(char *data, const Attribute &attr, keyEntry &entry)`
- **Purpose**: Insert a single key into an internal node (assumes space available)
- **Logic**:
  1. Find insertion position via `Tool::search()`
  2. Make room by shifting existing keys right
  3. Copy new key and child pointers
  4. Update slot metadata
- **Called By**: `Node::insertEntry()` when splitting child
- **Assumes**: `Node::haveSpace()` already verified

#### `void appendKey(char *data, const keyEntry &entry, const Attribute &attr)`
- **Purpose**: Add key to end of internal node (assumes space)
- **Used For**: Creating new root after split
- **Called By**: `Node::insertEntry()` (new root creation)

#### `bool haveSpace(char *data, const char *key, Attribute &attr)`
- **Purpose**: Check if internal node has room for one more key-child pair
- **Returns**: `true` if space available, `false` if full
- **Called By**: `Node::insertEntry()` before adding split key

#### `bool isNode(char *pageData)`
- **Purpose**: Determine if page is internal node or leaf
- **Logic**: Read NODE_TYPE from metadata
- **Returns**: `true` if internal, `false` if leaf
- **Called By**: Multiple functions for type checking

#### `void createNode(char *data, int type, int parent)`
- **Purpose**: Initialize an internal node page
- **Logic**:
  1. Clear page
  2. Set metadata (INFO_OFFSET, PARENT, NODE_TYPE)
  3. Write back metadata
- **Called By**: `Node::insertEntry()` when creating new root

#### `void getInfo(int *info, char *nodeData)`
- **Purpose**: Extract metadata array from node page
- **Metadata Fields**:
  ```
  info[INFO_OFFSET]  = Byte offset where metadata starts
  info[DATA_OFFSET]  = Byte offset where free space starts
  info[SLOT_NUM]     = Number of keys in node
  info[PARENT]       = Parent page number
  info[NODE_TYPE]    = INTERNAL or ROOT
  ```
- **Called By**: Nearly every function that reads node structure

#### `void print(IXFileHandle &ixFileHandle, const Attribute &attribute, int root, int depth, std::ostream &out)`
- **Purpose**: Recursively print tree as JSON
- **Logic**:
  1. Print keys at current node in JSON format
  2. Recursively print all children with proper indentation
- **Called By**: `IndexManager::printBTree()`, recursive self

---

### Level 3: Leaf Operations (Leaf)

#### `void insertEntry(char *leafData, const Attribute &attr, keyEntry &entry, RID &rid)`
- **Purpose**: Insert or append RID to a key in a leaf node
- **Logic**:
  ```
  Search for key location:
    ├─ If key exists → append RID to existing RID list
    │  (special case: single-key page may need RID distribution)
    │
    └─ If key doesn't exist → insert new key with one RID
       └─ Shift existing entries right
       └─ Copy key and first RID
       └─ Update metadata and slots
  ```
- **Called By**: `Node::insertEntry()` for leaf insertion
- **Calls**:
  - `Tool::search()` - Find insertion point
  - `Leaf::appendToKey()` - Append RID if key exists

#### `RC deleteEntry(char *leafData, const Attribute &attr, keyEntry &entry, RID &rid)`
- **Purpose**: Remove a specific RID from a key's RID list
- **Logic**:
  1. Search for the key in leaf
  2. Find matching RID in the RID list
  3. If found, remove it
  4. If RID list becomes empty, remove the key entirely
  5. Compact page by shifting data
- **Returns**: 0 if deleted, -1 if not found
- **Called By**: `Node::deleteEntry()`
- **Calls**:
  - `Tool::search()` - Find key
  - `Tool::shiftEntry()` - Compact page

#### `void split(char *data, char *newData)`
- **Purpose**: Divide a full leaf into two leaves
- **Logic**:
  ```
  Original: [key1/RID1,...,RID_k1] [key2/RID1,...,RID_k2] ... [keyN/RID1,...,RID_kN]
  
  Count N = number of keys
  d = N / 2  (split point)
  
  Left leaf:  keeps first d keys
  Right leaf: gets keys d through N-1
  
  Special case: If all keys are identical (single-key page):
    ├─ Left keeps RID 0 to m/2
    └─ Right gets RID m/2 to m
    (distributes RIDs across two leaves for duplicate key overflow)
  ```
- **Called By**: `Node::insertEntry()` when leaf is full
- **Calls**: `Tool::getSlot()`, `Tool::updateInfo()`, `Tool::updateSlot()`

#### `void appendToKey(char *leafData, int *info, const Attribute &attr, int slotNum, RID &rid)`
- **Purpose**: Add another RID to an existing key's RID list
- **Logic**:
  1. Locate the slot's RID list
  2. Append new RID at the end
  3. Increment rid_num counter
  4. Update metadata
- **Guard**: Checks if `rid_num >= SHRT_MAX` to prevent overflow
- **Called By**: `Leaf::insertEntry()` when key already exists

#### `bool haveSpace(char *data, const Attribute &attr, const char *key)`
- **Purpose**: Check if leaf has room for new key-RID pair
- **Logic**:
  ```
  Available = PAGE_SIZE - current_data - current_metadata
  Required = key_length + 1_RID + 1_slot
  
  Also check: rid_num < SHRT_MAX (prevent overflow)
  ```
- **Called By**: `Node::insertEntry()` before inserting into leaf

#### `void createLeaf(char *page, int parent, int pre, int next)`
- **Purpose**: Initialize a leaf node page
- **Parameters**:
  - `parent` - Parent page number
  - `pre` - Previous leaf in chain
  - `next` - Next leaf in chain
- **Called By**: `Node::insertEntry()` when splitting

#### `void getInfo(int *info, char *leafData)`
- **Purpose**: Extract metadata from leaf page
- **Metadata Fields** (same as Node + leaf-specific):
  ```
  info[PRE]   = Previous leaf page
  info[NEXT]  = Next leaf page
  ```
- **Called By**: Leaf operations

#### `void print(char *data, const Attribute &attr, std::ostream &out)`
- **Purpose**: Print leaf in JSON format
- **Format**: `{"keys": ["key1:[RID1,RID2,...]", "key2:[RID1,...]", ...]}`
- **Called By**: `Node::print()`

---

### Level 4: Scan Iterator (IX_ScanIterator)

#### Constructor `IX_ScanIterator()`
- **Purpose**: Initialize scan iterator
- **State**: All members set to default (pageNum=-1, slotNum=0, etc.)

#### Destructor `~IX_ScanIterator()`
- **Purpose**: Cleanup (minimal in current implementation)

#### `RC init(IXFileHandle &handle, const Attribute &attr, const void *low, const void *high, bool lowInclusive, bool highInclusive)`
- **Purpose**: Prepare iterator for range scan
- **Logic**:
  1. Copy low/high key bounds (NULL means unbounded)
  2. Store inclusivity flags
  3. Set initial position to root
  4. Call `moveToLeft()` to find first qualifying leaf
- **Called By**: `IndexManager::scan()`
- **Calls**: `IX_ScanIterator::moveToLeft()`

#### `RC getNextEntry(RID &rid, void *key)`
- **Purpose**: Retrieve next entry in scan range
- **Logic**:
  1. Get current slot from current page
  2. Check if key is within range via `inRange()`
  3. If out of range, return `IX_EOF`
  4. Copy key and RID to output
  5. Call `moveToNext()` to advance
- **Returns**: 0 on success, `IX_EOF` when scan complete
- **Called By**: User code in a loop

#### `RC close()`
- **Purpose**: Clean up scan resources
- **Frees**: `page`, `low`, `high` buffers
- **Called By**: User application

#### `void moveToLeft()`
- **Purpose**: Navigate to leftmost leaf containing first qualifying key
- **Logic**:
  ```
  Start at root:
    
    While page is INTERNAL NODE:
      ├─ If no low-key bound (low == NULL):
      │  └─ Always go to leftmost child (pageNum = first pointer)
      │
      └─ Else (have low-key bound):
         └─ Use searchPage() to find child
            └─ Child page number = searchPage(low)
         └─ Recursively descend
    
    When reach LEAF:
      ├─ Find slot matching or after low-key via Tool::search()
      ├─ Handle non-inclusive bounds by advancing past equal keys
      └─ Initialize slot/RID counters
  ```
- **Called By**: `init()` and `moveToNext()` when crossing page boundary

#### `void moveToNext()`
- **Purpose**: Advance to next RID in scan
- **Logic**:
  ```
  Increment ridNum (RID index within slot):
  
    While ridNum >= current_slot.rid_num:
      ├─ Move to next slot
      │
      └─ While slotNum >= slot_count:
         ├─ Move to next leaf page (via linked list)
         │  (access next pointer from leaf metadata)
         │
         └─ When on new leaf, reset slotNum=0
  ```
- **Called By**: `getNextEntry()` after returning current RID

#### `bool inRange(char *key)`
- **Purpose**: Check if key is within [low, high] range
- **Logic**:
  ```
  if low != NULL:
    compare(key, low):
      ├─ If key < low → out of range
      └─ If key == low && !lowInclusive → out of range
  
  if high != NULL:
    compare(high, key):
      ├─ If high < key → out of range
      └─ If high == key && !highInclusive → out of range
  
  Otherwise → in range
  ```
- **Called By**: `getNextEntry()`

---

### Level 5: Utility Functions (Tool)

#### `int search(char *data, Attribute &attr, char *key, int& pos, int& left, int& len)`
- **Purpose**: Binary search to find slot for a key
- **Logic**:
  ```
  Binary search on all slots in page:
    ├─ Compare key with each slot's key
    ├─ Find leftmost position where key would fit
    │
    └─ Return:
       ├─ pos   = byte offset of found/insertion position
       ├─ left  = slot index
       └─ len   = key length (from slot metadata)
  ```
- **Used By**: Insert/delete/scan operations
- **Returns**: pos=-1 if page is empty

#### `Slot getSlot(char *page, int i)`
- **Purpose**: Extract slot metadata for i-th key
- **Returns**: `Slot{offset, len, rid_num}`
- **Called By**: Nearly every function reading page structure

#### `void getKey(char *data, unsigned int pos, unsigned int len, char *key)`
- **Purpose**: Copy key data from page
- **Simple Wrapper**: Memcpy with zero-initialization

#### `void writeSlot(char *data, short offset, short len, short rid_num, int i)`
- **Purpose**: Write slot metadata for i-th key
- **Logic**: Construct `Slot` struct and copy to page metadata area

#### `void appendSlot(char *data, int *info, short len)`
- **Purpose**: Add a new slot at end (used during insert)
- **Updates**: Increments slot count, adjusts metadata offsets
- **Called By**: `Leaf::insertEntry()` for new keys

#### `void updateInfo(int *info, int slot_num, int data_offset, int info_offset)`
- **Purpose**: Update metadata array with new counts/offsets
- **Called By**: Many functions after modifying page

#### `void updateSlot(char *data, int *info, int dis, int i)`
- **Purpose**: Adjust all slots from index i onward by offset `dis`
- **Used For**: Compacting after delete or shifting after insert
- **Called By**: `Tool::shiftEntry()`, `Leaf::insertEntry()`

#### `void shiftEntry(char *data, int i, int pos, int len, int *info)`
- **Purpose**: Delete entry and compact page
- **Logic**:
  1. Clear entry data
  2. Move subsequent entries left
  3. Update all affected slot offsets
  4. Decrement data_offset
- **Called By**: `Leaf::deleteEntry()` when removing key

#### `void writeInfo(char *data, int *info)`
- **Purpose**: Write metadata array back to page
- **Storage**: Metadata stored at end of page (PAGE_SIZE - offset)

#### `float compare(char *key1, char *key2, const Attribute &attr)`
- **Purpose**: Compare two keys
- **Returns**:
  ```
  < 0  if key1 < key2
  0    if key1 == key2
  > 0  if key1 > key2
  ```
- **Supports**: TypeInt, TypeReal, TypeVarChar
- **Called By**: Search, split decision logic

#### `void moveBack(char *data, int pos, int len, int rightLen)`
- **Purpose**: Shift data right to make room for insertion
- **Logic**: `memmove(data + pos + len, data + pos, rightLen)`
- **Called By**: `Leaf::insertEntry()` when inserting in middle

#### `void buildNullBytes()` and `void mergeTwoTuple()`
- **Purpose**: Tuple merging utilities (used by query executor)
- **Not used in B+ tree operations**

---

## State Diagram: Key Insertion Flow

```
insertEntry(ixFileHandle, attr, key, rid)
    │
    ├─→ Root == -1?
    │   │
    │   ├─ YES: Create first leaf root
    │   │       ├─ Allocate new page
    │   │       └─ Leaf::insertEntry()
    │   │
    │   └─ NO: Node::insertEntry(root, ...)
    │
    └─→ Node::insertEntry(pageNum, key, rid, child)
        │
        ├─→ isNode(page)?
        │   │
        │   ├─ YES: Internal node
        │   │   ├─ searchPage(key) → childNum
        │   │   ├─ Recursively: insertEntry(childNum, key, rid, child)
        │   │   │
        │   │   └─ Check child split (child.left != -1)?
        │   │       │
        │   │       ├─ YES: Child split occurred
        │   │       │   ├─ haveSpace(key)?
        │   │       │   │
        │   │       │   ├─ YES: insertKey(key) into current node
        │   │       │   │
        │   │       │   └─ NO: Split current node
        │   │       │       ├─ Node::split() → new page
        │   │       │       ├─ Determine which child gets split key
        │   │       │       │
        │   │       │       └─ isRoot(page)?
        │   │       │           │
        │   │       │           ├─ YES: Create new root
        │   │       │           │       └─ setBTreeRoot(newRoot)
        │   │       │           │
        │   │       │           └─ NO: Propagate split up
        │   │       │
        │   │       └─ NO: No split needed
        │   │
        │   └─ NO: Leaf node
        │       └─ haveSpace(leaf, key)?
        │           │
        │           ├─ YES: Leaf::insertEntry() → done
        │           │
        │           └─ NO: Split leaf
        │               ├─ Leaf::split() → new leaf
        │               ├─ Determine which leaf gets new entry
        │               ├─ Insert into appropriate leaf
        │               │
        │               └─ Propagate split info to parent
        │                   └─ child.left=oldLeaf
        │                   └─ child.key=split key
        │                   └─ child.right=newLeaf
        │
        └─ writePage(pageNum, data)
```

---

## State Diagram: Range Scan Flow

```
scan(ixFileHandle, attr, lowKey, highKey, lowIncl, highIncl)
    │
    └─→ IX_ScanIterator::init()
        │
        ├─ Copy lowKey/highKey parameters
        ├─ Store inclusivity flags
        ├─ Set pageNum = root
        │
        └─ moveToLeft()
            │
            ├─→ WHILE isNode(page) AND not-single-page-tree:
            │   │
            │   ├─ If lowKey == NULL:
            │   │  └─ pageNum = leftmost child
            │   │
            │   └─ Else:
            │      └─ pageNum = searchPage(lowKey)
            │      └─ Recursive call moveToLeft()
            │
            └─ Reach LEAF:
                │
                ├─ Tool::search(lowKey) → find slot
                ├─ If slot key > lowKey: skip to next slot
                ├─ Initialize curRIDNum for current slot
                └─ slotNum = position in leaf

        Loop: getNextEntry(rid, key)
            │
            ├─ inRange(key)?
            │  │
            │  ├─ NO: return IX_EOF (scan complete)
            │  │
            │  └─ YES: 
            │      ├─ Copy key to output
            │      ├─ Copy rid[ridNum] to output
            │      │
            │      └─ moveToNext()
            │          │
            │          ├─ ridNum++
            │          │
            │          ├─ ridNum >= curRIDNum?
            │          │  │
            │          │  ├─ YES:
            │          │  │   ├─ slotNum++
            │          │  │   │
            │          │  │   └─ slotNum >= slotCount?
            │          │  │      │
            │          │  │      ├─ YES:
            │          │  │      │   ├─ pageNum = nextLeaf
            │          │  │      │   ├─ slotNum = 0
            │          │  │      │   └─ ridNum = 0
            │          │  │      │
            │          │  │      └─ NO: stay in leaf
            │          │  │
            │          │  └─ NO: stay in slot
            │          │
            │          └─ [next iteration of loop]
            │
            └─ return 0 and entry
```

---

## Memory Layout: Page Structure

### Leaf Page
```
┌─────────────────────────────────────────────────┐
│ Data Section (grows downward)                   │
│ [key1][RID1,...,RIDn][key2][RID1,...,RIDm]...  │
│                                                 │
│ Free space                                      │
│                                                 │
│ Metadata section (grows upward from end)        │
│ [slot_N-1] [slot_N-2] ... [slot_0]             │
│ [NODE_TYPE][NEXT][PRE][PARENT]...[INFO_OFFSET] │
└─────────────────────────────────────────────────┘
    0                                        PAGE_SIZE
```

### Internal Node Page
```
┌─────────────────────────────────────────────────┐
│ Data Section                                    │
│ [child0 ptr][key1][child1 ptr][key2]...        │
│                                                 │
│ Free space                                      │
│                                                 │
│ Metadata section                                │
│ [slot_N-1] ... [slot_0]                        │
│ [NODE_TYPE][PARENT]...[INFO_OFFSET]            │
└─────────────────────────────────────────────────┘
```

---

## Key Algorithms

### Binary Search (Tool::search)
```cpp
Finds the slot where a key belongs or exists
Time: O(log n) where n = number of keys per page
Used to avoid linear scan through slots
```

### Tree Split Algorithm (Node::split)
```cpp
When internal node is full:
1. Find middle key
2. Left node: keep first half of keys
3. Right node: get second half of keys
4. Middle key promoted to parent
5. Left child pointer = left node
6. Right child pointer = right node
```

### Leaf Split with Duplicate Keys
```cpp
Special case: Single-key page (all keys identical)
- When leaf contains only one key with many RIDs
- Split distributes RID list 50-50 to two leaves
- Maintains scan correctness for duplicate key scans
```

### Range Scan Routing
```cpp
To start scan at lowKey:
1. Traverse from root, using searchPage() 
2. At each internal node, route to child containing lowKey
3. When reach leaf, binary search for first slot >= lowKey
4. Account for inclusivity: skip slot if key==lowKey && !inclusive
```

---

## Function Relationship Matrix

| Function | Calls | Called By | Purpose |
|----------|-------|-----------|---------|
| insertEntry (pub) | Node::insertEntry | User app | Public insert |
| deleteEntry (pub) | Node::deleteEntry | User app | Public delete |
| scan (pub) | IX_ScanIterator::init | User app | Public scan |
| printBTree (pub) | Node::print | User app | Debug output |
| Node::insertEntry | Node::searchPage, Node::split, Leaf::insertEntry, Leaf::split | insertEntry (pub), recursive | Core insert logic |
| Node::deleteEntry | Node::searchPage, Leaf::deleteEntry | deleteEntry (pub), recursive | Core delete logic |
| Node::searchPage | Tool::search, Tool::compare | Node::insertEntry, Node::deleteEntry, IX_ScanIterator::moveToLeft | Route to child |
| Node::split | Tool::getSlot, Tool::updateInfo | Node::insertEntry | Split internal node |
| Leaf::insertEntry | Tool::search, Leaf::appendToKey | Node::insertEntry | Insert in leaf |
| Leaf::deleteEntry | Tool::search, Tool::shiftEntry | Node::deleteEntry | Delete from leaf |
| Leaf::split | Tool::getSlot, Tool::updateInfo, Tool::updateSlot | Node::insertEntry | Split leaf |
| IX_ScanIterator::init | IX_ScanIterator::moveToLeft | scan (pub) | Init scan |
| IX_ScanIterator::moveToLeft | Node::searchPage, Node::isNode, Tool::search, moveToLeft (recursive) | init, moveToNext | Navigate to leaf |
| IX_ScanIterator::getNextEntry | IX_ScanIterator::inRange, IX_ScanIterator::moveToNext | User app loop | Get next entry |
| Tool::search | Tool::getSlot, Tool::compare | Node::insertEntry, Leaf::insertEntry, IX_ScanIterator::moveToLeft | Binary search |
| Tool::compare | (type-dependent) | Tool::search, Node::insertEntry, IX_ScanIterator::inRange | Key comparison |

---

## Error Handling Notes

- **Negative page numbers** (`-1` or `NULL_NODE`) indicate:
  - Root doesn't exist yet
  - Leaf has no next/previous sibling
  
- **Entry not found** returns:
  - `RC -1` from `deleteEntry()` if key-RID pair not in index
  - `IX_EOF` from `getNextEntry()` when scan exhausted
  
- **Tree structure invariants**:
  - Leaf nodes always sorted by key
  - All keys in left subtree < parent key < right subtree
  - Leaves linked in order for sequential scans

---

## Performance Characteristics

| Operation | Complexity | Notes |
|-----------|-----------|-------|
| Insert | O(log n) | n = total entries, plus O(k) for key comparisons per level |
| Delete | O(log n) | Assumes no rebalancing (merge) on delete |
| Scan | O(k + m) | k = entries in result, m = leaf pages traversed |
| Search single key | O(log n) | Via searchPage routing |
| Page split | O(m) | m = entries per page (moving data) |

