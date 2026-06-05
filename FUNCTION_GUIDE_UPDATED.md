# B+ Tree Index Manager - Complete Function Guide (Updated Analysis)

## Executive Summary

After reviewing the refactored code (`src/ix/ix.cc` and `src/include/ix.h`), the implementation now features:

1. **Better Code Organization**: Static utility classes (`Tool`, `Node`, `Leaf`) with clear method signatures in header file
2. **Proper Encapsulation**: All tree operations delegated to static class methods
3. **Public State Management**: `IX_ScanIterator` has public members for scan state access
4. **Complete Type Support**: TypeInt, TypeReal, TypeVarChar with proper handling
5. **Duplicate Key Support**: Multiple RIDs per key with overflow prevention
6. **Leaf Linking**: Doubly-linked leaf chain for range scans (PRE/NEXT pointers)
7. **RM Integration**: RelationManager partially completed but index creation stub incomplete

---

## Core Architecture

### Class Hierarchy (Updated)

```
IndexManager (Singleton)
├─ Public API: createFile, destroyFile, openFile, closeFile
├─ Recursive Operations: insertEntry, deleteEntry, scan, printBTree
└─ Delegates to: Node, Leaf, IX_ScanIterator

IXFileHandle
├─ File Management: readPage, writePage, appendPage
├─ Root Tracking: getBTreeRoot, setBTreeRoot
└─ I/O Counters: ixReadPageCounter, ixWritePageCounter, ixAppendPageCounter

IX_ScanIterator (Instance-based)
├─ Public State: low, high, page, pageNum, slotNum, ridNum
├─ Range Query Methods: init, getNextEntry, close
├─ Navigation: moveToLeft, moveToNext, inRange

Tool (Static Utility Class)
├─ Key Operations: compare, search, getSlot, getKey, writeSlot
├─ Memory Operations: moveBack, updateSlot, shiftEntry, writeInfo
├─ Bit Operations: isNull, setNull
└─ Tuple Support: buildNullBytes, mergeTwoTuple

Node (Static Utility Class)
├─ Navigation: searchPage, isNode
├─ Insertion: insertEntry, insertKey, appendKey
├─ Deletion: deleteEntry, removeKey
├─ Structure Management: createNode, split, haveSpace, getInfo
└─ Debug: print

Leaf (Static Utility Class)
├─ Entry Management: insertEntry, deleteEntry, appendToKey, equal
├─ Structure: createLeaf, split, getInfo, haveSpace
└─ Debug: print
```

### Key Data Structures

```cpp
#define NULL_NODE -1
#define Slot_Size sizeof(Slot)

struct Slot {
    short offset;      // Byte position of key in page
    short len;         // Key length (TypeInt/Real: 4, TypeVarChar: 4 + string length)
    short rid_num;     // Count of RIDs associated with key (max = SHRT_MAX)
};

struct keyEntry {
    int left;          // Left child pointer (internal nodes) or -1
    char *key;         // Dynamically allocated key buffer
    int right;         // Right child pointer (internal nodes) or -1
    
    // Constructors provided:
    keyEntry();
    keyEntry(int left, char *key, int right);
};

struct RID {
    int pageNum;       // Page where record stored
    int slotNum;       // Slot in that page
};

// Node type enumeration
enum {
    ROOT = 0,    // Root node (internal)
    NODE = 1,    // Internal node (routing)
    LEAF = 2     // Leaf node (data storage)
};

// Metadata array indices
enum {
    NODE_TYPE = PAGE_INFO_NUM,
    PARENT,
    PRE,           // Previous sibling (leaf chain)
    NEXT,          // Next sibling (leaf chain)
    TREE_NODE_SIZE
};
```

---

## Complete Function Reference

### Level 0: Public API (IndexManager - Singleton)

#### `static IndexManager &instance()`
- **Pattern**: Singleton with static variable initialization
- **Concurrency**: C++11 thread-safe (compiler-guaranteed)
- **Usage**: `IndexManager::instance().insertEntry(...)`
- **Lifecycle**: Single instance for entire database session

---

#### `RC createFile(const std::string &fileName)`
- **Purpose**: Create new index file on disk
- **Delegation**: `PagedFileManager::instance().createFile(fileName)`
- **Parameters**: `fileName` - path to index file
- **Returns**: 0 on success, error code otherwise
- **State Change**: Creates empty file with metadata page (page 0)
- **Called By**: RelationManager::createIndex

---

#### `RC destroyFile(const std::string &fileName)`
- **Purpose**: Delete index file from disk
- **Delegation**: `PagedFileManager::instance().destroyFile(fileName)`
- **Side Effects**: Deallocates all allocated pages
- **Safety**: Called when table dropped

---

#### `RC openFile(const std::string &fileName, IXFileHandle &ixFileHandle)`
- **Purpose**: Open index for read/write operations
- **Logic**:
  ```
  1. Call PagedFileManager::openFile() to get FileHandle
  2. Associate with ixFileHandle.fileHandle
  3. Root page initialized but not read yet
     (read on first getBTreeRoot() call)
  ```
- **Validation**: Returns error if file doesn't exist
- **Precondition**: File must have been created first

---

#### `RC closeFile(IXFileHandle &ixFileHandle)`
- **Purpose**: Close open index file, flush buffers
- **Delegation**: `PagedFileManager::instance().closeFile(ixFileHandle.fileHandle)`
- **Safety**: Called in ~IXFileHandle if not manually closed
- **Important**: After close, file handle becomes invalid

---

#### `RC insertEntry(IXFileHandle &ixFileHandle, const Attribute &attribute, const void* key, const RID &rid)`

**Signature Update**: Now uses const correctness
- **Purpose**: Insert key-RID pair into index
- **Parameters**:
  - `attribute` - Key type (TypeInt, TypeReal, TypeVarChar)
  - `key` - Pointer to key value (fixed size for Int/Real, variable for VarChar)
  - `rid` - Record ID to associate with key
- **Algorithm**:
  ```
  1. Get current root page number
     root = ixFileHandle.getBTreeRoot()
  
  2. If root == -1 (first insertion):
     ├─ Allocate page 1 for first leaf
     ├─ Initialize as leaf with parent=NULL_NODE
     ├─ Set root page metadata to page 1
     ├─ Insert (key, rid) into leaf
     └─ Return
  
  3. Else (tree exists):
     └─ Call Node::insertEntry(root, attribute, key_entry, rid, child_split_info)
        ├─ Recursively descend internal nodes
        ├─ Insert into appropriate leaf
        ├─ Propagate splits upward
        └─ If root splits: create new root, update root pointer
  ```
- **Duplicate Key Handling**:
  - Multiple RIDs per key stored in slot.rid_num array
  - When RID list reaches SHRT_MAX: prevent further appending
  - Special leaf split distributes RIDs 50-50 to two leaves
- **Returns**: 0 on success
- **Time Complexity**: O(log₂ n) tree traversal + O(log₂ m) per-page binary search

---

#### `RC deleteEntry(IXFileHandle &ixFileHandle, const Attribute &attribute, const void* key, const RID &rid)`

**Signature Update**: Const correctness added
- **Purpose**: Remove key-RID pair from index
- **Algorithm**:
  ```
  1. Get root page
  2. Call Node::deleteEntry(root, key_entry, rid)
     ├─ Traverse internal nodes via searchPage()
     ├─ Find key in leaf
     ├─ Remove RID from RID list
     └─ If RID list empty: remove key entirely
     └─ Compact page (shift data left, update offsets)
  3. Return status
  ```
- **Current Limitation**: NO rebalancing (merge) on underflow
  - Nodes can become sparse but remain valid
  - Future enhancement: implement merge on parent underflow
- **Returns**: 0 if found and deleted, -1 if not found
- **Side Effect**: Page is rewritten to disk only if modified

---

#### `RC scan(IXFileHandle &ixFileHandle, const Attribute &attribute, const void *lowKey, const void *highKey, bool lowKeyInclusive, bool highKeyInclusive, IX_ScanIterator &ix_ScanIterator)`

- **Purpose**: Initialize iterator for range scan query
- **Parameters**:
  - `lowKey`/`highKey` - Query bounds (NULL means unbounded)
  - `lowKeyInclusive`/`highKeyInclusive` - Boundary inclusion flags
- **Logic**:
  ```
  Call ix_ScanIterator.init() with parameters
  ├─ Initializes scan state
  ├─ Positions iterator at first matching entry
  └─ Returns 0 if scan valid, -1 if error
  ```
- **Usage Pattern**:
  ```cpp
  IX_ScanIterator iter;
  IndexManager::instance().scan(handle, attr, low, high, 
                                true, true, iter);
  RID rid;
  void *key = new char[max_key_size];
  while (iter.getNextEntry(rid, key) != IX_EOF) {
      process(rid, key);
  }
  iter.close();
  ```
- **Efficiency**: O(k + m) where k = result entries, m = leaf pages

---

#### `RC printBTree(IXFileHandle &ixFileHandle, const Attribute &attribute, std::ostream &out) const`

- **Purpose**: Debug/testing utility - print tree structure
- **Output Format**: JSON tree representation
  ```json
  {
    "keys": ["10", "20", "30"],
    "children": [
      {"keys": ["5", "7"], "children": []},
      ...
    ]
  }
  ```
- **Leaf Format**:
  ```json
  {
    "keys": [
      "key1:[RID(p,s), RID(p,s), ...]",
      "key2:[RID(p,s)]",
      ...
    ]
  }
  ```
- **Called By**: Test code for tree validation
- **Performance**: O(n) full tree traversal

---

### Level 1: IXFileHandle - File and Root Management

#### Constructor: `IXFileHandle()`
```cpp
IXFileHandle() {
    ixReadPageCounter = 0;
    ixWritePageCounter = 0;
    ixAppendPageCounter = 0;
    rootPage = new char [PAGE_SIZE];  // Buffer for root metadata
}
```
- **Initialization**: All counters zeroed, buffer allocated
- **Note**: fileHandle member left uninitialized (set by openFile)

---

#### Destructor: `~IXFileHandle()`
```cpp
~IXFileHandle() {
    if (fileHandle.fd != nullptr) {
        PagedFileManager::instance().closeFile(fileHandle);
    }
    delete [] rootPage;
}
```
- **Safety Guard**: Checks if file still open before closing
- **Memory**: Properly deallocates root page buffer
- **Idempotent**: Safe to call even if already closed

---

#### `RC collectCounterValues(unsigned &readPageCount, unsigned &writePageCount, unsigned &appendPageCount)`
- **Purpose**: Get I/O statistics from underlying PagedFileManager
- **Returns**: Delegates to `fileHandle.collectCounterValues()`
- **Used By**: Performance monitoring, test validation

---

#### `int getBTreeRoot()`
- **Purpose**: Get current B+ tree root page number
- **Algorithm**:
  ```
  1. Check if file has pages
     if (fileHandle.getNumberOfPages() == 0) return -1
  
  2. Read metadata page (page 0)
     readPage(0, rootPage)
  
  3. Extract root number (first 4 bytes)
     memcpy(&root, rootPage, sizeof(int))
  
  4. Return root or -1 if invalid
  ```
- **Caching**: Root stored in rootPage buffer for repeated access
- **Called By**: All insert/delete/scan operations at start
- **Returns**: Page number >= 1, or -1 if tree empty

---

#### `void setBTreeRoot(unsigned num)`
- **Purpose**: Update root page number after tree growth
- **Algorithm**:
  ```
  1. Write new root to buffer
     memcpy(rootPage, &num, sizeof(int))
  
  2. Persist to disk (page 0)
     writePage(0, rootPage)
  ```
- **Called By**: `Node::insertEntry()` when root splits
- **Visibility**: Change visible to all handles on next getBTreeRoot()

---

#### `RC readPage(PageNum pageNum, void *data)`
- **Purpose**: Load a page into memory buffer
- **Implementation**:
  ```cpp
  memset(data, 0, PAGE_SIZE);  // Safety: zero-init
  return fileHandle.readPage(pageNum, data);
  ```
- **Wrapper Benefit**: Automatic buffer clearing prevents garbage data
- **Safety**: Even if readPage fails, buffer is zeroed

---

#### `RC writePage(PageNum pageNum, const void *data)`
- **Purpose**: Persist a page to disk
- **Delegation**: Direct forward to `fileHandle.writePage()`
- **Called By**: All tree modifications (insert, delete, split)

---

#### `RC appendPage(const void *data)`
- **Purpose**: Add new page to end of file
- **Returns**: Implicit page number (sequential after last page)
- **Called By**: Node/Leaf split operations when creating new pages

---

### Level 2: IX_ScanIterator - Range Scan Operations

**Design Note**: Iterator state is fully PUBLIC for flexibility

#### Public State Members
```cpp
char* low;              // Low key bound (NULL = no lower limit)
char* high;             // High key bound (NULL = no upper limit)
char* page;             // Current page buffer
bool lowInclusive;      // Include entries equal to low
bool highInclusive;     // Include entries equal to high
int pageNum;            // Current leaf page (-1 = EOF)
int slotNum;            // Current slot index in leaf
int ridNum;             // Current RID index in slot
int curCount;           // Number of slots in current leaf
int curRIDNum;          // Number of RIDs in current slot
IXFileHandle* fileHandle;  // Reference to open file
Attribute attr;         // Key attribute type
```

---

#### `RC init(IXFileHandle &handle, const Attribute &attr, const void *low, const void *high, bool lowInclusive, bool highInclusive)`

- **Purpose**: Initialize scan iterator with query bounds
- **Algorithm**:
  ```
  1. Validate preconditions
     if (handle.fileHandle.fd == nullptr) return -1  // File not open
     if (handle.getBTreeRoot() == -1) return -1      // Tree empty
  
  2. Copy query bounds (type-aware)
     if (low != NULL):
         this->low = new char[PAGE_SIZE]
         memset(this->low, 0, PAGE_SIZE)
         switch (attr.type):
             case TypeInt/Real:
                 memcpy(this->low, low, sizeof(int))
             case TypeVarChar:
                 int strLen
                 memcpy(&strLen, low, sizeof(int))
                 memcpy(this->low, low, sizeof(int) + strLen)
     (Similar for high)
  
  3. Store inclusivity flags
     this->lowInclusive = lowInclusive
     this->highInclusive = highInclusive
  
  4. Initialize scan position
     pageNum = handle.getBTreeRoot()
     slotNum = 0
     ridNum = 0
  
  5. Allocate page buffer
     page = new char[PAGE_SIZE]
  
  6. Navigate to first matching entry
     moveToLeft()
     └─ Descends from root to leftmost qualifying leaf
     └─ Positions at first RID in range
  
  7. Return 0 if success
  ```
- **Memory Allocation**: Responsible for `low`, `high`, `page` buffers
- **Called By**: `IndexManager::scan()`

---

#### `RC getNextEntry(RID &rid, void *key)`

- **Purpose**: Retrieve next entry in scan range
- **Algorithm**:
  ```
  1. Check if scan exhausted
     if (pageNum == -1) return IX_EOF
  
  2. Get current slot
     slot = Tool::getSlot(page, slotNum)
  
  3. Copy key to output
     memcpy(key, page + slot.offset, slot.len)
  
  4. Verify key is in range
     if (!inRange(static_cast<char*>(key))):
         memset(key, 0, slot.len)
         return IX_EOF
  
  5. Extract current RID
     memcpy(&rid, page + slot.offset + slot.len + sizeof(RID) * ridNum, sizeof(RID))
  
  6. Advance to next RID/slot/leaf
     moveToNext()
  
  7. Return 0 (entry retrieved)
  ```
- **Return Values**:
  - `0` = Entry successfully returned
  - `IX_EOF` (-1) = Scan complete or out of range
- **Multiple Calls**: Typical loop continues until IX_EOF
- **Memory**: Caller provides buffers for key and RID

---

#### `RC close()`
- **Purpose**: Clean up scan resources
- **Cleanup**:
  ```cpp
  delete [] page;
  if (low != nullptr) delete [] low;
  if (high != nullptr) delete [] high;
  ```
- **Idempotent**: Safe to call multiple times (NULL check guards)
- **Required**: Must call after scan complete to prevent leaks

---

#### `void moveToLeft()`

- **Purpose**: Navigate from root to first qualifying leaf
- **Complex Algorithm**:
  ```
  RECURSIVE DESCENT:
  
  While pageNum valid AND page is INTERNAL NODE:
      │
      ├─ Read page into buffer
      │  fileHandle->readPage(pageNum, page)
      │
      ├─ If page is internal (isNode check):
      │  │
      │  ├─ If no low-key bound (low == NULL):
      │  │  └─ Always go to leftmost child
      │  │     pageNum = memcpy from first child pointer at page start
      │  │
      │  └─ Else (have low-key bound):
      │     └─ Route via searchPage
      │        pageNum = Node::searchPage(page, attr, low)
      │     └─ searchPage returns child containing/after lowKey
      │
      └─ Recursively call moveToLeft()
         └─ Descends to next level
  
  LEAF POSITIONING (when reach leaf):
  
  ├─ Get leaf metadata
  │  Leaf::getInfo(info, page)
  │  curCount = info[SLOT_NUM]
  │
  ├─ Initialize RID counter
  │  slot = Tool::getSlot(page, 0)
  │  curRIDNum = slot.rid_num
  │
  └─ If no low-key bound (low == NULL):
     │ ├─ Start at first slot
     │ │  slotNum = 0
     │ │  ridNum = 0
     │ │
     │ └─ Skip if first slot has no RIDs
     │    while (ridNum >= curRIDNum && pageNum != -1):
     │        slotNum++, ridNum = 0, read next page
     │
     └─ Else (have low-key bound):
        │
        ├─ Binary search for position
        │  Tool::search(page, attr, low, offset, id, len)
        │  └─ Finds slot matching or after lowKey
        │
        ├─ If search found no slot (id == -1):
        │  └─ lowKey > all keys in leaf
        │  └─ pageNum = -1  // Will return IX_EOF
        │
        ├─ Set slot position
        │  slotNum = id
        │  slot = Tool::getSlot(page, slotNum)
        │  curRIDNum = slot.rid_num
        │
        └─ Handle non-inclusive lower bound
           if (!lowInclusive):
               while (compare(low, current_key) == 0):
                   moveToNext()
               └─ Skip to first key > lowKey
           
           └─ If after skipping, slotNum >= curCount:
              └─ moveToNext()  // Advance to next leaf
  ```
- **Key Insight**: Exploits sorted order to efficiently position
- **Called By**: `init()` (initial positioning), `moveToNext()` (page boundary)
- **Leaf Chain Usage**: Linked list allows forward traversal

---

#### `void moveToNext()`

- **Purpose**: Advance to next RID in result set
- **Algorithm**:
  ```
  1. Increment ridNum (next RID in current slot)
     ridNum++
  
  2. While ridNum >= curRIDNum (exhausted RIDs in slot):
     
     ├─ Increment slotNum (next slot in leaf)
     │  slotNum++
     │
     └─ While slotNum >= curCount (exhausted slots in leaf):
        
        ├─ Move to next leaf via chain
        │  Leaf::getInfo(info, page)
        │  pageNum = info[NEXT]  // Follow linked list
        │
        ├─ If pageNum == -1:
        │  └─ break  // No more leaves
        │
        ├─ Read new leaf
        │  fileHandle->readPage(pageNum, page)
        │  slotNum = 0
        │
        ├─ Get new metadata
        │  Leaf::getInfo(info, page)
        │  curCount = info[SLOT_NUM]
        │
        └─ For new slot
            slot = Tool::getSlot(page, 0)
            curRIDNum = slot.rid_num
     
     └─ ridNum = 0  // Reset for new slot
  ```
- **Efficiency**: Leverages leaf chain for O(1) leaf traversal
- **Called By**: `getNextEntry()` after returning each RID

---

#### `bool inRange(char* key)`

- **Purpose**: Verify key is within query bounds
- **Algorithm**:
  ```
  if (low != NULL):
      cmp = Tool::compare(key, low, attr)
      if (cmp < 0):           // key < low
          return false
      if (cmp == 0 && !lowInclusive):
          return false        // key == low && exclusive
  
  if (high != NULL):
      cmp = Tool::compare(high, key, attr)
      if (cmp < 0):           // high < key
          return false
      if (cmp == 0 && !highInclusive):
          return false        // high == key && exclusive
  
  return true                 // Within [low, high]
  ```
- **Called By**: `getNextEntry()`
- **Performance**: Fast early exit prevents returning invalid entries

---

### Level 3: Tool - Static Utility Class

All methods are `static` (no instance state).

#### `static float compare(char* key1, char* key2, Attribute& attr)`

- **Purpose**: Compare two keys
- **Type-Specific Logic**:
  ```
  TypeInt:
    int v1, v2
    memcpy(&v1, key1, sizeof(int))
    memcpy(&v2, key2, sizeof(int))
    return (v1 < v2) ? -1 : (v1 > v2) ? 1 : 0
  
  TypeReal:
    float v1, v2
    memcpy(&v1, key1, sizeof(float))
    memcpy(&v2, key2, sizeof(float))
    return (v1 < v2) ? -1 : (v1 > v2) ? 1 : 0
  
  TypeVarChar:
    int len1, len2
    memcpy(&len1, key1, sizeof(int))
    memcpy(&len2, key2, sizeof(int))
    int minLen = min(len1, len2)
    int cmp = memcmp(key1 + sizeof(int), key2 + sizeof(int), minLen)
    if (cmp != 0) return cmp
    return (len1 < len2) ? -1 : (len1 > len2) ? 1 : 0
  ```
- **Returns**:
  - `< 0` if key1 < key2
  - `0` if key1 == key2
  - `> 0` if key1 > key2
- **Called By**: Binary search, scan range checking, split decisions
- **Critical**: Determines sort order correctness

---

#### `static void search(char *data, Attribute &attr, char *key, int& pos, int& left, int& len)`

- **Purpose**: Binary search to find slot for key
- **Algorithm**:
  ```
  1. Get metadata
     getInfo(info, data)
  
  2. Binary search
     l = 0, r = info[SLOT_NUM] - 1
     
     while (l <= r):
         mid = l + (r - l) / 2
         slot = getSlot(data, mid)
         middle = key at slot[mid]
         
         cmp = compare(middle, key, attr)
         
         if (cmp < 0):       // middle < key
             l = mid + 1     // Search upper half
         else:               // middle >= key
             r = mid - 1     // Search lower half
  
  3. Return state
     pos = slot[l].offset OR info[DATA_OFFSET] if l == count
     left = l  (slot index or count)
     len = slot[l].len OR 0 if l == count
  ```
- **Time Complexity**: O(log m) where m = slots per page
- **Called By**: Insert, delete, scan operations
- **Invariant**: Returns leftmost position where key would fit

---

#### `static Slot getSlot(char *page, int i)`

- **Purpose**: Extract slot metadata for i-th key
- **Layout**:
  ```
  Page memory (backward from PAGE_SIZE):
  
  PAGE_SIZE-1
      ↑
      │ [unused space]
      │
      │ [metadata array: TREE_NODE_SIZE ints]
      │
      │ [slot metadata: (i+1) entries]
  addr = PAGE_SIZE - TREE_NODE_SIZE*sizeof(int) - (i+1)*Slot_Size
      ↑
  PAGE_SIZE-Slot_Size
  ```
- **Implementation**:
  ```cpp
  base = page + PAGE_SIZE - sizeof(int) * TREE_NODE_SIZE
  addr = base - Slot_Size * (i + 1)
  Slot slot
  memcpy(&slot, addr, Slot_Size)
  return slot
  ```
- **Complexity**: O(1) direct access
- **Called By**: Nearly all page operations

---

#### `static void getKey(char *data, unsigned int pos, unsigned int len, char *key)`

- **Purpose**: Extract key data from page
- **Implementation**:
  ```cpp
  memset(key, 0, PAGE_SIZE)  // Safety clear
  memcpy(key, data + pos, len)
  ```
- **Safety**: Zero-initializes destination
- **Called By**: Comparison, output operations

---

#### `static void writeSlot(char *data, short offset, short len, short rid_num, int i)`

- **Purpose**: Write slot metadata for i-th entry
- **Implementation**:
  ```cpp
  Slot slot = {offset, len, rid_num}
  addr = data + PAGE_SIZE - TREE_NODE_SIZE*sizeof(int) - Slot_Size*(i+1)
  memset(addr, 0, Slot_Size)  // Clear first
  memcpy(addr, &slot, Slot_Size)
  ```
- **Called By**: Insert, delete, split operations

---

#### `static void appendSlot(char *data, int *info, short len)`

- **Purpose**: Add new slot at end (for new key insertion)
- **Logic**:
  ```
  Slot slot = {info[DATA_OFFSET], len, 1}
  addr = data + PAGE_SIZE - info[INFO_OFFSET] - Slot_Size
  memcpy(addr, &slot, Slot_Size)
  
  info[INFO_OFFSET] += Slot_Size
  info[SLOT_NUM]++
  ```
- **Called By**: `Leaf::insertEntry()` for new keys

---

#### `static void updateInfo(int *info, int slot_num, int data_offset, int info_offset)`

- **Purpose**: Batch update metadata fields
- **Logic**:
  ```cpp
  info[SLOT_NUM] = slot_num
  info[DATA_OFFSET] = data_offset
  info[INFO_OFFSET] = info_offset
  ```
- **Called By**: After modifying page structure

---

#### `static void updateSlot(char *data, int *info, int dis, int i)`

- **Purpose**: Adjust all slots from index i by offset `dis`
- **Used For**: Compacting after delete or shifting after insert
- **Loop**:
  ```cpp
  for (int j = i; j < info[SLOT_NUM]; j++) {
      Slot slot = getSlot(data, j)
      slot.offset += dis
      writeSlot(data, slot.offset, slot.len, slot.rid_num, j)
  }
  ```
- **Called By**: After making room or compacting

---

#### `static void shiftEntry(char *data, int i, int pos, int len, int *info)`

- **Purpose**: Delete entry and compact page
- **Algorithm**:
  ```
  1. Clear entry data
     memset(data + pos, 0, len)
  
  2. Shift remaining data left
     memmove(data + pos, data + pos + len, info[DATA_OFFSET] - pos - len)
  
  3. Update slot offsets
     updateSlot(data, info, -len, i + 1)
  
  4. Update info
     info[DATA_OFFSET] -= len
     memset(data + info[DATA_OFFSET], 0, len)
     writeInfo(data, info)
  ```
- **Called By**: `Leaf::deleteEntry()` when removing key

---

#### `static void moveBack(char *data, int offset, int distance, int length)`

- **Purpose**: Shift data right to make room
- **Implementation**: `memmove(data + offset + distance, data + offset, length)`
- **Called By**: `Leaf::insertEntry()` when inserting in middle
- **Safety**: memmove handles overlapping regions correctly

---

#### `static void writeInfo(char* data, int* info)`

- **Purpose**: Persist metadata array back to page
- **Storage**: End of page, working backward
- **Implementation**:
  ```cpp
  base = data + PAGE_SIZE
  for (int i = 0; i < TREE_NODE_SIZE; i++) {
      memcpy(base - (i+1)*sizeof(int), &info[i], sizeof(int))
  }
  ```
- **Called By**: After any metadata change

---

### Level 4: Node - Static Internal Node Class

#### `static bool isNode(char* pageData)`

- **Purpose**: Determine page type
- **Logic**:
  ```cpp
  getInfo(info, pageData)
  type = info[NODE_TYPE]
  return (type != LEAF)  // true if ROOT or NODE
  ```
- **Returns**: `true` for internal, `false` for leaf
- **Called By**: All traversal logic

---

#### `static void createNode(char *data, int type, int parent)`

- **Purpose**: Initialize internal node page
- **Logic**:
  ```
  1. Clear page
     memset(data, 0, PAGE_SIZE)
  
  2. Initialize metadata
     info[INFO_OFFSET] = sizeof(int) * TREE_NODE_SIZE
     info[PARENT] = parent
     info[NODE_TYPE] = type  (ROOT or NODE)
     (others zeroed)
  
  3. Persist metadata
     writeInfo(data, info)
  ```
- **Called By**: `Node::insertEntry()` when growing tree

---

#### `static void getInfo(int* info, char* data)`

- **Purpose**: Extract metadata array from node
- **Layout**: Same as Leaf, stored at end of page
- **Fields**:
  ```
  info[INFO_OFFSET]  = Metadata area size in bytes
  info[DATA_OFFSET]  = Free space start
  info[SLOT_NUM]     = Count of keys
  info[PARENT]       = Parent page (-1 if root)
  info[NODE_TYPE]    = ROOT, NODE, or LEAF
  info[PRE]          = Unused (leaves only)
  info[NEXT]         = Unused (leaves only)
  ```
- **Called By**: Almost all operations

---

#### `static int searchPage(char *page, Attribute attribute, char *low)`

- **Purpose**: Route key to appropriate child page
- **Algorithm**:
  ```
  1. Get metadata and count
     getInfo(info, page)
     count = info[SLOT_NUM]
  
  2. If empty:
     return leftmost child
     memcpy(&child, page, sizeof(int))
  
  3. Else binary search
     l = 0, r = count - 1
     while (l <= r):
         mid = l + (r - l) / 2
         slot = getSlot(page, mid)
         mid_key = key at slot[mid]
         
         cmp = compare(low, mid_key, attr)
         
         if (cmp < 0):
             r = mid - 1    // low < mid_key, go left
         else:
             l = mid + 1    // low >= mid_key, go right
  
  4. Return child pointer
     if (l == 0):
         return left_child of slot[0]
     else:
         return right_child of slot[l-1]
  ```
- **Returns**: Page number to descend into
- **Called By**: Tree traversal

---

#### `static bool haveSpace(char *data, const char *key, Attribute& attr)`

- **Purpose**: Check room for new key-child pair
- **Calculation**:
  ```
  getInfo(info, data)
  available = PAGE_SIZE - info[DATA_OFFSET] - info[INFO_OFFSET]
  
  keyLen = 4  (default for int/real)
  if (attr.type == TypeVarChar):
      memcpy(&keyLen, key, sizeof(int))
      keyLen += sizeof(int)
  
  required = keyLen + sizeof(int) + Slot_Size  // key + child_ptr + slot
  
  return (available >= required)
  ```
- **Called By**: Before inserting split key
- **Returns**: true if fits, false if overflow

---

#### `static void insertKey(char *data, keyEntry entry, Attribute &attr)`

- **Purpose**: Insert single key into internal node (space verified)
- **Algorithm**:
  ```
  1. Find insertion position
     search(data, attr, entry.key, pos, idx, len)
  
  2. Calculate key size
     attrLen = 4  (Int/Real default)
     if (attr.type == TypeVarChar):
         memcpy(&attrLen, entry.key, sizeof(int))
         attrLen += sizeof(int)
     dis = attrLen + sizeof(int)  // key + right_child
  
  3. Make room
     memmove(data + pos + dis, data + pos, info[DATA_OFFSET] - pos)
  
  4. Copy data
     memcpy(data + pos - sizeof(int), entry.left, sizeof(int))  // left child
     memcpy(data + pos, entry.key, attrLen)                     // key
     memcpy(data + pos + attrLen, entry.right, sizeof(int))     // right child
  
  5. Write slot metadata
     writeSlot(data, pos, attrLen, 1, idx)
  
  6. Update info
     updateInfo(info, info[SLOT_NUM] + 1, info[DATA_OFFSET] + dis, ...)
  
  7. Update subsequent slot offsets
     updateSlot(data, info, dis, idx + 1)
  ```
- **Called By**: `Node::insertEntry()` when splitting child
- **Assumes**: Space already verified via `haveSpace()`

---

#### `static void appendKey(char *data, keyEntry &entry, Attribute& attr)`

- **Purpose**: Add key to end (used for new root)
- **Simpler than insertKey**: No compacting needed
- **Called By**: Creating new root after split

---

#### `static void split(char *data, char *page, char* middle)`

- **Purpose**: Split full internal node
- **Algorithm**:
  ```
  1. Get metadata and count
     getInfo(info, data)
     count = info[SLOT_NUM]
  
  2. Find split point
     d = count / 2
     slot_d = getSlot(data, d)
  
  3. Calculate data split
     len = slot_d.offset + slot_d.len + sizeof(int)
     dataLen = info[DATA_OFFSET] - len
     infoLen = Slot_Size * (count - d)
  
  4. Transfer right half
     memcpy(page, data + len, dataLen)  // Data
     memcpy(page metadata area, info area, infoLen)  // Slots
  
  5. Update left node
     info[SLOT_NUM] = d
     info[DATA_OFFSET] = len
     writeInfo(data, info)
     memset(data + len, 0, dataLen)
     memset(old slot area, 0, infoLen)
  
  6. Update right node
     getInfo(newInfo, page)
     newInfo[SLOT_NUM] = count - d
     newInfo[DATA_OFFSET] = dataLen
     writeInfo(page, newInfo)
     adjustSlots(page, -len)  // Shift to start of page
  
  7. Extract promoted key
     slot_d = getSlot at split boundary
     memcpy(middle, data + slot_d.offset, slot_d.len)
  ```
- **Called By**: `Node::insertEntry()` on overflow
- **Returned**: middle array has promoted key

---

#### `static RC deleteEntry(...)`

- **Purpose**: Recursively delete from tree
- **Algorithm**:
  ```
  1. Read current page
  2. If internal node:
     ├─ Find child via searchPage()
     └─ Recursive deleteEntry on child
  3. Else (leaf):
     ├─ Call Leaf::deleteEntry()
     └─ Write back if modified
  ```
- **Limitation**: No merge implementation
- **Returns**: 0 if success, -1 if not found

---

#### `static void removeKey(...)`

- **Purpose**: Remove key from internal node (future merge support)
- **Current**: Placeholder for future implementation
- **Not Called**: In current codebase

---

#### `static void print(...)`

- **Purpose**: Print internal node structure
- **JSON Format**: Keys array + recursive children

---

### Level 5: Leaf - Static Leaf Node Class

#### `static void createLeaf(char *page, int parent, int pre, int next)`

- **Purpose**: Initialize leaf node page
- **Parameters**:
  - `parent` - Parent page number
  - `pre` - Previous leaf (-1 if first)
  - `next` - Next leaf (-1 if last)
- **Implementation**: Similar to createNode but sets leaf pointers
- **Called By**: `Node::insertEntry()` during split

---

#### `static void getInfo(int* info, char* leafData)`

- **Purpose**: Extract leaf metadata
- **Includes PRE/NEXT**: Leaf-specific doubly-linked pointers
- **Called By**: Leaf operations

---

#### `static bool haveSpace(char *data, const Attribute &attr, const char *key)`

- **Purpose**: Check room for new key-RID pair
- **Algorithm**:
  ```
  getInfo(info, data)
  available = PAGE_SIZE - info[DATA_OFFSET] - info[INFO_OFFSET]
  
  keyLen = 4
  if (attr.type == TypeVarChar):
      memcpy(&keyLen, key, sizeof(int))
      keyLen += sizeof(int)
  
  required = keyLen + sizeof(RID) + Slot_Size
  
  GUARD: Prevent RID overflow
  ├─ search for existing key
  └─ if found and slot.rid_num >= SHRT_MAX:
     └─ return false  // Can't append another RID
  
  return (available >= required)
  ```
- **Called By**: Before inserting into leaf
- **New Feature**: RID overflow prevention

---

#### `static void insertEntry(char* leafData, const Attribute& attr, keyEntry& entry, RID& rid)`

- **Purpose**: Insert or append RID to leaf key
- **Algorithm**:
  ```
  1. Get metadata
     getInfo(info, leafData)
  
  2. Find insertion point
     search(leafData, attr, entry.key, offset, left, keyLen)
  
  3. If offset != info[DATA_OFFSET] (key found):
     ├─ Get existing key
     ├─ Compare with new key
     ├─ If equal:
     │  └─ appendToKey() to add RID
     │  └─ return
     │
     └─ Else (different key):
        └─ Insert as new key (continue below)
  
  4. Make room
     moveBack(leafData, offset, len + sizeof(RID), info[DATA_OFFSET] - offset)
  
  5. Move slot metadata
     memmove(info_pos - Slot_Size, info_pos, Slot_Size * num)
  
  6. Copy key and RID
     memcpy(leafData + offset, entry.key, len)
     memcpy(leafData + offset + len, rid, sizeof(RID))
  
  7. Write slot
     writeSlot(leafData, offset, len, 1, left)
  
  8. Update info and slots
     updateInfo(info, info[SLOT_NUM] + 1, ...)
     updateSlot(leafData, info, len + sizeof(RID), left + 1)
  ```
- **Called By**: `Node::insertEntry()` for leaf insertion
- **Duplicate Handling**: Appends to existing key if found

---

#### `static void appendToKey(char *data, int* info, const Attribute &attr, int i, RID &rid)`

- **Purpose**: Add RID to existing key's list
- **Algorithm**:
  ```
  1. Get slot metadata
     slot = getSlot(data, i)
  
  2. Check for overflow guard (NEW)
     if (slot.rid_num >= SHRT_MAX):
         └─ Cannot append (would overflow)
         └─ Return or error
  
  3. Calculate RID position
     pos = data + slot.offset + slot.len + sizeof(RID) * slot.rid_num
  
  4. Append new RID
     memcpy(pos, &rid, sizeof(RID))
  
  5. Update slot metadata
     slot.rid_num++
     writeSlot(data, slot.offset, slot.len, slot.rid_num, i)
  
  6. Update page info if needed
     updateInfo(info, ...)
  ```
- **Called By**: `Leaf::insertEntry()` for duplicate keys
- **Guard**: Prevents rid_num overflow at SHRT_MAX

---

#### `static RC deleteEntry(char *leafData, const Attribute &attr, keyEntry &entry, RID &rid)`

- **Purpose**: Remove RID from key or remove key if last RID
- **Algorithm**:
  ```
  1. Find key in leaf
     search(leafData, attr, entry.key, offset, left, len)
     if (offset == info[DATA_OFFSET]):
         return -1  // Not found
  
  2. Get slot
     slot = getSlot(leafData, left)
  
  3. Find matching RID in list
     found = false
     for (int j = 0; j < slot.rid_num; j++):
         pos = leafData + slot.offset + slot.len + sizeof(RID) * j
         if (equal(rid, pos, sizeof(RID))):
             found = true
             break
     if (!found):
         return -1
  
  4. If found last RID: remove entire key
     if (slot.rid_num == 1):
         shiftEntry(leafData, left, slot.offset, 
                    slot.len + sizeof(RID), info)
  
  5. Else: remove just the RID
     ├─ Shift subsequent RIDs left
     ├─ Decrement slot.rid_num
     └─ writeSlot(...)
  
  6. Return 0 (deleted)
  ```
- **Returns**: 0 if deleted, -1 if not found
- **Called By**: `Node::deleteEntry()`

---

#### `static void split(char *data, char *newData)`

- **Purpose**: Divide full leaf into two leaves
- **Standard Algorithm**:
  ```
  1. Get metadata
     getInfo(info, data)
     count = info[SLOT_NUM]
  
  2. Find split point
     d = count / 2
     slot_d = getSlot(data, d - 1)
  
  3. Calculate pivot
     len = slot_d.offset + slot_d.len + sizeof(RID) * slot_d.rid_num
  
  4. Transfer right half
     dataLen = info[DATA_OFFSET] - len
     infoLen = Slot_Size * (count - d)
     memcpy(newData, data + len, dataLen)
     memcpy(newData metadata, old metadata, infoLen)
  
  5. Update left leaf
     info[SLOT_NUM] = d
     info[DATA_OFFSET] = len
     writeInfo(data, info)
  
  6. Update right leaf
     getInfo(newInfo, newData)
     newInfo[SLOT_NUM] = count - d
     newInfo[DATA_OFFSET] = dataLen
     writeInfo(newData, newInfo)
     updateSlot(newData, newInfo, -len, 0)  // Adjust offsets
  ```
- **Special Case** (DUPLICATE KEYS):
  ```
  If leaf has single key (all entries are same key):
    ├─ Split RID list 50-50 instead of key boundary
    ├─ Left:  [key][RID_0 to RID_m/2]
    └─ Right: [key][RID_m/2+1 to RID_m]
    
    Purpose:
    ├─ Prevents RID list overflow on single page
    └─ Enables proper scanning of duplicate keys
  ```
- **Called By**: `Node::insertEntry()` on leaf overflow

---

#### `static bool equal(RID &rid, char *pos, int len)`

- **Purpose**: Compare RID with memory position
- **Implementation**: `memcmp(&rid, pos, len) == 0`
- **Called By**: `Leaf::deleteEntry()` for RID search

---

#### `static void print(char *data, const Attribute &attr, std::ostream &out)`

- **Purpose**: Print leaf in JSON format
- **Output**:
  ```json
  {
    "keys": [
      "key1:[RID(p,s),RID(p,s),...]",
      "key2:[RID(p,s)]",
      ...
    ]
  }
  ```
- **Called By**: `Node::print()` during tree printing

---

## RelationManager Integration (Incomplete)

### `createIndex()` Function Status

**Current State**: STUB IMPLEMENTATION

```cpp
RC RelationManager::createIndex(const std::string &tableName, 
                                const std::string &attributeName) {
    // Create instance for RBFM & Index Manager
    RecordBasedFileManager &rbfm = RecordBasedFileManager::instance();
    IndexManager &ixm = IndexManager::instance();
    
    std::string ixFileName = createIndexFile(tableName, attributeName);
    
    // INCOMPLETE: Need to implement:
    // 1. ixm.createFile(ixFileName)
    // 2. Open file and get IXFileHandle
    // 3. Get table attributes
    // 4. Scan table records and insert into index
    // 5. Return 0 on success
}
```

**Missing Steps**:
1. Create index file via IndexManager
2. Open index file
3. Retrieve table schema to identify index attribute type
4. Scan all existing records in table
5. For each record, extract attribute value and RID, insert into index
6. Close index file

**Other RM Functions**: `destroyIndex()`, `indexScan()` are stubs returning -1

---

## Memory Management & Safety

### Buffer Allocation Rules
- **Key buffers**: Allocated dynamically in scan iterators (size = PAGE_SIZE)
- **Root page**: Managed by IXFileHandle
- **Page buffers**: Allocated locally in functions, freed after use
- **Metadata arrays**: Allocated as `int[TREE_NODE_SIZE]` on stack

### Leak Prevention
- All `new` paired with corresponding `delete []`
- `IX_ScanIterator::close()` must be called to prevent page/key leaks
- Destructor guards against double-free (NULL checks)

---

## Performance Summary

| Operation | Complexity | Notes |
|-----------|-----------|-------|
| Insert | O(log₂ n) | Tree height + O(log₂ m) binary search per page |
| Delete | O(log₂ n) | No rebalancing cost |
| Scan | O(k + m) | k = result entries, m = leaf pages |
| Comparison | O(1) or O(v) | v = varchar length |
| Page Split | O(m) | m = entries per page (data movement) |
| Page Merge | O(m) | Not implemented (future enhancement) |

---

## Key Improvements from Initial Implementation

1. **Static Classes**: Better encapsulation and organization
2. **Method Signatures**: All in header file for clarity
3. **Const Correctness**: Updated function signatures
4. **RID Overflow Guard**: Prevents rid_num > SHRT_MAX
5. **Duplicate Key Split**: Special handling for single-key pages
6. **Leaf Linking**: Doubly-linked leaves for efficient scans
7. **Public Iterator State**: Allows direct access for testing
8. **Comprehensive Comments**: Better code maintainability

---

## Known Limitations & Future Enhancements

### Limitations
1. No merge on underflow (nodes stay sparse)
2. No write-ahead logging (crash recovery not implemented)
3. No page caching (each operation re-reads pages)
4. Index creation stub incomplete
5. Variable key size overhead (all slots store full length)

### Future Enhancements
1. **Implement merge**: Rebalance siblings on underflow
2. **Lazy deletion**: Mark entries deleted, clean up later
3. **Compression**: Variable-length slot encoding
4. **Caching**: Page buffer pool to reduce I/O
5. **Concurrency**: Locking for multi-threaded access
6. **Persistence**: Write-ahead log for recovery

