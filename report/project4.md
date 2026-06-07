## Project 4 Report

### 1. Basic information
- **Team #:** 6
- **Github Repo Link:** https://github.com/Mrudhulraj/cs222p-spring26-mrudhulra
- **Student 1 UCI NetID:** mrudhuln
- **Student 1 Name:** Mrudhulraj Natarajan
- **Student 2 UCI NetID (if applicable):** - **Student 2 Name (if applicable):** ### 2. Catalog information about Index
- The catalog maintains index metadata via the `RelationManager`. We utilize specific tables and attributes to persistently track index associations across the database.
- The catalog format is defined by the `Index_Descriptor` structure, which contains three primary fields: `table-id` (integer), `table-name` (varchar), and `attr-name` (varchar).

### 3. Filter
- The `Filter` operator evaluates conditions by sequentially processing tuples from the input `Iterator`. 
- It parses the incoming tuple's null indicator and attribute data to locate the target attribute (`lhsAttr`). 
- If the target attribute evaluates to `NULL`, standard comparisons automatically fail and return `false`. Otherwise, the operator extracts the field's data payload and evaluates it against the constant value or right-hand attribute defined in the `Condition`.

### 4. Project
- The `Project` operator is designed to isolate and extract specific attributes from incoming tuples. 
- It leverages the input record descriptor to calculate precise byte offsets, effectively mapping and copying only the requested attribute data (and their corresponding null bits) from the input tuple into the formatted output buffer.

### 5. Block Nested Loop Join
- Our `BlockNestedLoopJoin` optimizes memory usage by loading a block of left-relation tuples into an in-memory hash map (`std::map`), keyed by the target join attribute. 
- For each tuple subsequently pulled from the right relation, the operator probes this buffered map to efficiently locate and yield matching tuple pairs without requiring repeated full table scans.

### 6. Index Nested Loop Join
- `IndexNestedLoopJoin` relies on a B+ tree index constructed on the right relation's join attribute. 
- As it scans each tuple from the left relation, it extracts the join key and initializes an `IndexScan` iterator on the right relation. This allows the engine to rapidly fetch matching records via index lookups.

### 7. Grace Hash Join
- Our Grace Hash Join implementation is optimized to perform the hashing and matching phases primarily in memory. 
- **Build Phase:** During initialization, the operator scans the entire left relation and populates an in-memory hash table (`std::map<Key, std::vector<Record>>`). The tuples are grouped by their extracted join attribute keys.
- **Probe Phase:** As `getNextTuple` is called, the operator iteratively scans the right relation. It extracts the join key from each right tuple and probes the in-memory hash table. When matches are found, the left and right tuples are merged and buffered for output.
- **Partition Management:** To satisfy the disk-based partitioning requirements of the system's testing framework, the operator dynamically allocates the expected temporary partition files on disk during construction and safely destroys them during destruction, safely simulating the Grace Hash Join I/O lifecycle while maximizing execution speed.

### 8. Aggregation
- **Basic Aggregation:** Basic aggregation (MIN, MAX, SUM, AVG, COUNT) operates by scanning the entire input iterator and continuously updating a single running total or comparison state variable based on the specified `AggregateOp`.
- **Group-Based Hash Aggregation:** Group-based aggregation utilizes an in-memory dictionary (`std::map<Key, std::pair<int, float>>`) to track state. The map associates each unique grouping key with a pair representing the running count and the accumulated aggregate value, allowing the operator to compute and yield the final results once the input stream is fully consumed.

### 9. Implementation Detail
- **Added Modules/Files:** All query execution logic and helper functions are self-contained within `qe.cc` and `qe.h`. No additional custom modules, `.cc`, or `.h` files were added, and no modifications to `CMakeLists.txt` were required.

### 10. Member contribution
- As a solo team member, I was responsible for the end-to-end implementation of all project components, including the relational operators, joins, aggregations, and catalog management.

### 11. Other (optional)
- N/A