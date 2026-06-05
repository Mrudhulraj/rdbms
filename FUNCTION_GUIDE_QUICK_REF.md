# B+ Tree Implementation - Quick Reference & Analysis

## File Structure Changes

### Before (Original)
```
src/ix/ix.cc      - All implementations mixed together
src/include/ix.h  - Minimal structure
src/rm/rm.cc      - Basic RM without indexing
```

### After (Updated/Refactored)
```
src/ix/ix.cc      - Organized with static class implementations
src/include/ix.h  - Full method signatures for Tool, Node, Leaf, IX_ScanIterator
src/rm/rm.cc      - RM with incomplete index support
```

---

## Class Organization Summary

### 1. IndexManager (Singleton)
```
┌─────────────────────────────────────┐
│  IndexManager (Public API)          │
├─────────────────────────────────────┤
│ + createFile()                      │
│ + destroyFile()                     │
│ + openFile()                        │
│ + closeFile()                       │
│ + insertEntry() ──→ Node::insert    │
│ + deleteEntry() ──→ Node::delete    │
│ + scan() ──────────→ IX_ScanIterator│
│ + printBTree() ──→ Node::print      │
└─────────────────────────────────────┘
         ↓                   ↓
    PagedFileManager    Node/Leaf/Tool
```

### 2. IXFileHandle
```
┌──────────────────────────────┐
│  IXFileHandle                │
├──────────────────────────────┤
│ - fileHandle: FileHandle     │
│ - rootPage: char[PAGE_SIZE]  │
│ - read/write counters        │
├──────────────────────────────┤
│ + getBTreeRoot()             │
│ + setBTreeRoot()             │
│ + readPage()                 │
│ + writePage()                │
│ + appendPage()               │
└──────────────────────────────┘
```

### 3. IX_ScanIterator
```
┌────────────────────────────────────┐
│  IX_ScanIterator (Instance)        │
├────────────────────────────────────┤
│ + Public State Members             │
│   - low, high (query bounds)       │
│   - page (current leaf buffer)     │
│   - pageNum, slotNum, ridNum       │
│   - fileHandle, attr               │
├────────────────────────────────────┤
│ + Methods                          │
│   - init()                         │
│   - getNextEntry()                 │
│   - close()                        │
│   - moveToLeft() [navigation]      │
│   - moveToNext()  [advancement]    │
│   - inRange()     [validation]     │
└────────────────────────────────────┘
```

### 4. Tool (Static Utilities)
```
┌──────────────────────────────────┐
│  Tool (All Static Methods)       │
├──────────────────────────────────┤
│ KEY OPERATIONS:                  │
│ + compare() - key comparison     │
│ + search()  - binary search      │
│ + getSlot() - extract metadata   │
│ + getKey()  - copy key from page │
│ + writeSlot() - update metadata  │
│                                  │
│ MEMORY OPERATIONS:               │
│ + moveBack() - shift right       │
│ + updateSlot() - update offsets  │
│ + shiftEntry() - delete+compact  │
│ + writeInfo() - persist metadata │
│ + appendSlot() - add new slot    │
│                                  │
│ BIT OPERATIONS:                  │
│ + isNull() - check null bit      │
│ + setNull() - set null bit       │
│                                  │
│ TUPLE UTILITIES:                 │
│ + buildNullBytes() - from tuple  │
│ + mergeTwoTuple() - combine      │
└──────────────────────────────────┘
```

### 5. Node (Static Internal Nodes)
```
┌──────────────────────────────────────┐
│  Node (Internal Node Operations)     │
├──────────────────────────────────────┤
│ NAVIGATION:                          │
│ + searchPage() ─→ route to child     │
│ + isNode()    ─→ check node type     │
│                                      │
│ INSERTION:                           │
│ + insertEntry() ─→ recursive insert  │
│ + insertKey()   ─→ single key insert │
│ + appendKey()   ─→ append to end     │
│                                      │
│ DELETION:                            │
│ + deleteEntry() ─→ recursive delete  │
│ + removeKey()   ─→ key removal       │
│                                      │
│ STRUCTURE:                           │
│ + createNode() ──→ initialize        │
│ + split()      ──→ divide on overflow│
│ + haveSpace()  ──→ check capacity    │
│ + getInfo()    ──→ extract metadata  │
│                                      │
│ DEBUG:                               │
│ + print()      ──→ JSON output       │
└──────────────────────────────────────┘
```

### 6. Leaf (Static Leaf Nodes)
```
┌────────────────────────────────────┐
│  Leaf (Leaf Node Operations)       │
├────────────────────────────────────┤
│ ENTRY MANAGEMENT:                  │
│ + insertEntry()  ─→ insert/append  │
│ + deleteEntry()  ─→ remove RID     │
│ + appendToKey()  ─→ add RID        │
│ + equal()        ─→ RID compare    │
│                                    │
│ STRUCTURE:                         │
│ + createLeaf()   ─→ initialize     │
│ + split()        ─→ divide on fill │
│ + getInfo()      ─→ extract meta   │
│ + haveSpace()    ─→ capacity check │
│                                    │
│ DEBUG:                             │
│ + print()        ─→ JSON output    │
└────────────────────────────────────┘
```

---

## Data Flow: Key Operations

### Insert Flow
```
User Code
    ↓
IndexManager::insertEntry(handle, attr, key, rid)
    ↓
root = handle.getBTreeRoot()
    ├─ if root == -1: initialize leaf root
    │
    └─ else: Node::insertEntry(root, attr, keyEntry, rid, child_split)
             ├─ if is_internal_node:
             │  ├─ searchPage() → find child
             │  └─ recursive insertEntry(child, ...)
             │     └─ propagate splits upward
             │
             └─ if is_leaf_node:
                ├─ if haveSpace(leaf, key):
                │  └─ Leaf::insertEntry(key, rid)
                │     ├─ if key_exists: appendToKey()
                │     └─ else: insert_new_key()
                │
                └─ else: split_leaf()
                   ├─ Leaf::split() → new leaf
                   ├─ insert to appropriate leaf
                   └─ return split_info to parent
```

### Scan Flow
```
User Code
    ↓
IndexManager::scan(handle, attr, low, high, lowIncl, highIncl, iterator)
    ↓
IX_ScanIterator::init(handle, attr, low, high, lowIncl, highIncl)
    ├─ Copy bounds
    ├─ Initialize state
    └─ moveToLeft()
       ├─ Traverse internal nodes
       ├─ Route via searchPage()
       └─ Position in leaf
           ├─ Binary search for low
           ├─ Handle non-inclusive
           └─ Initialize counters

User Loop:
    while (iterator.getNextEntry(rid, key) != IX_EOF):
        ├─ Get slot metadata
        ├─ Check inRange(key)
        ├─ Copy key and RID
        ├─ moveToNext()
        │  ├─ ridNum++
        │  └─ Advance through slots/leaves
        └─ Return entry
```

### Delete Flow
```
User Code
    ↓
IndexManager::deleteEntry(handle, attr, key, rid)
    ↓
Node::deleteEntry(root, keyEntry, rid)
    ├─ if is_internal_node:
    │  ├─ searchPage(key) → find child
    │  └─ recursive deleteEntry(child, ...)
    │
    └─ if is_leaf_node:
       ├─ Leaf::deleteEntry(key, rid)
       │  ├─ search for key
       │  ├─ find matching RID
       │  └─ if found:
       │     ├─ if last_RID: remove_key()
       │     │  └─ Tool::shiftEntry() → compact
       │     └─ else: decrement_rid_count()
       │
       └─ write page back
```

---

## Memory Layout: Page Structure

### Internal Node Page
```
┌─────────────────────────────────────────────────┐
│ Byte 0 (Start)                                  │
│                                                 │
│ Data Section (grows downward)                  │
│ [child0 ptr][key1][child1 ptr][key2][...]      │
│                                                 │
│ Free Space                                      │
│                                                 │
│ Metadata Section (grows upward from end)        │
│ [slot_N-1] [slot_N-2] ... [slot_0]             │
│ [NODE_TYPE][PARENT][...][INFO_OFFSET]          │
│                                                 │
└─ PAGE_SIZE (4096 bytes)
```

### Leaf Node Page
```
┌─────────────────────────────────────────────────┐
│ Byte 0 (Start)                                  │
│                                                 │
│ Data Section (grows downward)                  │
│ [key1][RID1...RIDm][key2][RID1...RIDn][...]    │
│                                                 │
│ Free Space                                      │
│                                                 │
│ Metadata Section (grows upward from end)        │
│ [slot_N-1] ... [slot_0]                        │
│ [NODE_TYPE][NEXT][PRE][PARENT]...[INFO_OFFSET] │
│                                                 │
└─ PAGE_SIZE
```

### Slot Structure
```
struct Slot {
    short offset;    // Position in page where key starts
    short len;       // Key length (includes 4-byte VarChar prefix)
    short rid_num;   // Count of RIDs (for leaf nodes only)
};

// In page, RIDs stored as:
// [offset] [offset+len] [offset+len+sizeof(RID)*0]
//                       ↑ first RID
//          [offset+len+sizeof(RID)*1]
//                       ↑ second RID
//          ...
//          [offset+len+sizeof(RID)*(rid_num-1)]
//                       ↑ last RID
```

---

## Type Support Matrix

| Type | Storage | Comparison | Notes |
|------|---------|-----------|-------|
| TypeInt | 4 bytes | Integer (< 0, =0, >0) | Signed 32-bit |
| TypeReal | 4 bytes | Float (< 0, =0, >0) | IEEE 754 single |
| TypeVarChar | 4 + n bytes | String (lexicographic) | 4-byte length prefix |

---

## Duplicate Key Handling

### Standard Case: Multiple Keys
```
Leaf: [key1/RID1] [key2/RID2,RID3] [key3/RID4]
       │ 1 RID    │ 2 RIDs          │ 1 RID
```

### Edge Case: Single Key Overflow
```
Before Split:
Leaf: [key1/RID1,RID2,...,RID_m]
       └─ Many RIDs for same key

Special Split (50-50 RID distribution):
Left:  [key1/RID1,RID2,...,RID_{m/2}]
Right: [key1/RID_{m/2+1},...,RID_m]

Reason: Prevents RID list overflow and enables correct scans
```

### Duplicate Key Scan
```
Scan [key1...key1] with low=key1 inclusive:
    
1. moveToLeft()
   ├─ Navigate to first leaf
   └─ Find first slot with key1
   
2. Loop getNextEntry():
   ├─ Return RID1 for key1
   ├─ Return RID2 for key1 (same key)
   ├─ moveToNext() stays in slot until ridNum exhausted
   ├─ Then moveToNext() advances to next leaf if needed
   │  (via NEXT pointer, all with same key)
   └─ Repeat until key changes
   
Result: All RIDs for key1 returned across multiple leaves
```

---

## Leaf Linking (Doubly-Linked List)

### Structure
```
Leaf Page Metadata:
├─ info[PRE]  = page number of previous leaf (-1 if first)
└─ info[NEXT] = page number of next leaf (-1 if last)

Visual:
Leaf_0 ←→ Leaf_1 ←→ Leaf_2 ←→ Leaf_3
(PRE=-1)  (PRE=0)  (PRE=1)  (PRE=2)
(NEXT=1)  (NEXT=2) (NEXT=3) (NEXT=-1)
```

### Usage
```
moveToNext() when advancing across pages:
    while (slotNum >= curCount):
        pageNum = info[NEXT]  ← Follow chain
        if (pageNum == -1): break
        read new leaf
        slotNum = 0, ridNum = 0
```

---

## RelationManager Integration Status

### Completed
- ✅ Database catalog management (Tables, Columns)
- ✅ Table creation/deletion
- ✅ Tuple insert/delete/update/read
- ✅ Attribute add/drop (with position management)
- ✅ Table scanning with filters

### Incomplete
- ❌ `createIndex()` - Stub only
- ❌ `destroyIndex()` - Returns -1
- ❌ `indexScan()` - Not implemented
- ❌ Index file population (no reverse scan)

### What's Needed for createIndex()
```cpp
RC RelationManager::createIndex(tableName, attributeName) {
    // 1. Create index file
    ixm.createFile(indexFileName)
    
    // 2. Get table attributes
    getAttributes(tableName, attrs)
    
    // 3. Find indexed attribute type
    attr_idx = findAttribute(attributeName, attrs)
    
    // 4. Open file handles
    FileHandle fh
    IXFileHandle ixfh
    rbfm.openFile(tableName, fh)
    ixm.openFile(indexFileName, ixfh)
    
    // 5. Scan table and populate index
    RBFM_ScanIterator iter
    rbfm.scan(fh, attrs, "", NO_OP, nullptr, {attributeName}, iter)
    
    RID rid
    char *key = new char[attr.length]
    while (iter.getNextRecord(rid, key) != RBFM_EOF):
        ixm.insertEntry(ixfh, attr, key, rid)
    
    // 6. Cleanup
    iter.close()
    ixm.closeFile(ixfh)
    rbfm.closeFile(fh)
    
    return 0
}
```

---

## Performance Characteristics

### Time Complexity
```
Operation         │ Complexity      │ Notes
─────────────────┼─────────────────┼─────────────────────────
Insert            │ O(log n)        │ Tree height + page search
Delete            │ O(log n)        │ No rebalancing cost
Single Key Lookup │ O(log n)        │ Via internal nodes
Range Scan        │ O(k + m)        │ k=entries, m=leaf pages
Page Split        │ O(p)            │ p=entries per page
Page Merge        │ O(p)            │ NOT IMPLEMENTED
```

### Space Complexity
```
Tree Size         │ O(n)            │ n = total entries
Avg Node Fullness │ 50%             │ Due to split strategy
Leaf Overhead     │ O(n/p)          │ p=page capacity
```

### I/O Operations
```
Insert:   3-4 I/Os (worst case with splits)
Delete:   2-3 I/Os
Scan:     1 I/O per leaf page
Split:    2 reads + 2 writes (redistribute)
```

---

## Key Features & Enhancements

### Current Implementation
1. ✅ **Duplicate Key Support**: Multiple RIDs per key
2. ✅ **RID Overflow Prevention**: Check rid_num < SHRT_MAX
3. ✅ **Special Leaf Split**: 50-50 RID distribution for single-key pages
4. ✅ **Range Scans**: Efficient O(k+m) with leaf chain
5. ✅ **Type Support**: Int, Real, VarChar
6. ✅ **Binary Search**: O(log m) per-page search
7. ✅ **Recursive Operations**: Clean tree traversal

### Missing Features
1. ❌ **Merge on Underflow**: Nodes stay sparse
2. ❌ **Write-Ahead Logging**: No crash recovery
3. ❌ **Page Caching**: Each op re-reads pages
4. ❌ **Concurrency**: No locking
5. ❌ **Index Creation**: RM integration incomplete

---

## Testing Recommendations

### Unit Tests
- [ ] Single insert/delete
- [ ] Repeated inserts until split
- [ ] Duplicate key handling
- [ ] RID overflow prevention
- [ ] Leaf split validation
- [ ] Range scan with various bounds
- [ ] Empty tree operations

### Integration Tests
- [ ] Full table index population
- [ ] Combined insert + scan + delete
- [ ] Type handling (Int, Real, VarChar)
- [ ] RM integration (createIndex)
- [ ] Tree structure validation (printBTree)

### Edge Cases
- [ ] Duplicate keys spanning multiple leaves
- [ ] VarChar with special characters
- [ ] Non-inclusive scan bounds
- [ ] Unbounded scans (NULL low/high)
- [ ] Single-entry tree operations
- [ ] Maximum page capacity

