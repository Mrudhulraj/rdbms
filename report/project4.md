## Project 4 Report


### 1. Basic information
- Team #: 6
- Github Repo Link: https://github.com/Mrudhulraj/cs222p-spring26-mrudhulra
- Student 1 UCI NetID: mrudhuln
- Student 1 Name: Mrudhulraj Natarajan
- Student 2 UCI NetID (if applicable):
- Student 2 Name (if applicable):

### 2. Catalog information about Index
- Show your catalog information about an index (tables, columns).

  - The implementation manages index information via the RelationManager. The catalog consists of specific tables and attributes that track index associations.
  - The Index_Descriptor structure defines the catalog format as containing table-id (int), table-name (varchar), and attr-name (varchar).



### 3. Filter
- Describe how your filter works (especially, how you check the condition.)
  - The Filter operator works by iterating through the input Iterator.

  - It evaluates conditions by parsing the input tuple's null indicator and attribute data.

  - It checks if the lhsAttr matches the condition, handles potential NULL values by returning false for standard comparisons, and compares the field value against the constant or attribute provided in the Condition.


### 4. Project
- Describe how your project works.
  - The Project operator transforms incoming tuples to contain only the projected attributes.
  - It then uses the record descriptor to map attribute positions from the input data to the output buffer.


### 5. Block Nested Loop Join
- Describe how your block nested loop join works (especially, how you manage the given buffers.)
  - The BlockNestedLoopJoin works by loading a block of tuples from the left relation into an in-memory buffer.
  - For each tuple in the right relation, it iterates through the buffered left-side tuples to find matches based on the join condition.


### 6. Index Nested Loop Join
- Describe how your index nested loop join works.
  - IndexNestedLoopJoin utilizes an index on the join attribute of the right relation.
  - For each tuple produced by the left relation, it extracts the join attribute value and performs an index scan on the right relation to find corresponding matching tuples.


### 7. Grace Hash Join (If you have implemented this feature)
- Describe how your grace hash join works (especially, in-memory structure).
Not implemented yet


### 8. Aggregation
- Describe how your basic aggregation works.
  - The Aggregate operator computes values (MIN, MAX, SUM, AVG, COUNT) by scanning the input iterator and maintaining a running total or comparison state based on the aggregate attribute type.
- Describe how your group-based aggregation works. (If you have implemented this feature)
  - The Aggregate operator uses a std::map<Key, std::pair<int, float>> (the groupMap) as an in-memory structure to store intermediate results for each unique grouping attribute value.


### 9. Implementation Detail
- Have you added your own module or source file (.cc or .h)?
  Clearly list the changes on files and CMakeLists.txt, if any.
  - I have maintained everything within the single file qe.cc and have helper functions within the same file


- Other implementation details:



### 10. Member contribution (for team of two)
- Explain how you distribute the workload in team.



### 11. Other (optional)
- Freely use this section to tell us about things that are related to the project 4, but not related to the other sections (optional)



- Feedback on the project to help improve the project. (optional)