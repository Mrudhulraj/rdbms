#ifndef _rm_h_
#define _rm_h_

#include <string>
#include <vector>

#include "src/include/rbfm.h"
#include "src/include/ix.h"
#define TABLES_TUPLE_SIZE 50*2+4*3+1
#define COLUMNS_TUPLE_SIZE 50+4*5+1
#define INDEX_TUPLE_SIZE 50*2+4*3+1

namespace PeterDB {
#define RM_EOF (-1)  // end of a scan operator

    const std::vector<Attribute> Index_Descriptor = {
            {
                    "table-id",
                    TypeInt,
                    (AttrLength)4
            },
            {
                    "table-name",
                    TypeVarChar,
                    (AttrLength)50
            },
            {
                    "attr-name",
                    TypeVarChar,
                    (AttrLength)50
            }
    };

    class RM_ScanIterator{
    public:
        RM_ScanIterator() = default;
        ~RM_ScanIterator() = default;
        RC getNextTuple(RID &rid, void *data);
        RC close();

        FileHandle fh;
        RBFM_ScanIterator rbfm_iter;
    };

    class RM_IndexScanIterator {
    public:
        RM_IndexScanIterator() = default;
        ~RM_IndexScanIterator() = default;
        RC getNextEntry(RID &rid, void *key);
        RC close();

        IX_ScanIterator iter;
        IXFileHandle ixFileHandle;
    };

    struct AttrSort{
        int pos;
        Attribute attr;
        bool active;
        bool operator<(const AttrSort &other) const{
            return pos < other.pos;
        }
    };

    class RelationManager {
    public:
        static RelationManager &instance();

        RC createCatalog();
        RC deleteCatalog();
        RC createTable(const std::string &tableName, const std::vector<Attribute> &attrs);
        RC deleteTable(const std::string &tableName);
        RC getAttributes(const std::string &tableName, std::vector<Attribute> &attrs);
        RC insertTuple(const std::string &tableName, const void *data, RID &rid);
        RC deleteTuple(const std::string &tableName, const RID &rid);
        RC updateTuple(const std::string &tableName, const void *data, const RID &rid);
        RC readTuple(const std::string &tableName, const RID &rid, void *data);
        RC printTuple(const std::vector<Attribute> &attrs, const void *data, std::ostream &stream);
        RC readAttribute(const std::string &tableName, const RID &rid, const std::string &attributeName, void *data);
        void buildIndexTuple(int id, const std::string &tableName, const std::string &attrName, char *tuple);

        RC scan(const std::string &tableName,
                const std::string &conditionAttribute,
                const CompOp compOp,
                const void *value,
                const std::vector<std::string> &attributeNames,
                RM_ScanIterator &rm_ScanIterator);

        RC dropAttribute(const std::string &tableName, const std::string &attributeName);
        RC addAttribute(const std::string &tableName, const Attribute &attr);
        RC createIndex(const std::string &tableName, const std::string &attributeName);
        RC destroyIndex(const std::string &tableName, const std::string &attributeName);
        bool containAttribute(const std::string &tableName, const std::string &attrbuteName);
        RC indexScan(const std::string &tableName, const std::string &attributeName, const void *lowKey, const void *highKey, bool lowKeyInclusive, bool highKeyInclusive, RM_IndexScanIterator &rm_IndexScanIterator);

    protected:
        RelationManager();
        ~RelationManager();
        RelationManager(const RelationManager &);
        RelationManager &operator=(const RelationManager &);

    private:
        RecordBasedFileManager &rbfm;
        std::vector<Attribute> tables_attrs;
        std::vector<Attribute> columns_attrs;

        RC insertTablesRecord(FileHandle &fh, int table_id, const std::string &table_name, const std::string &file_name);
        RC insertColumnsRecord(FileHandle &fh, int table_id, const std::string &column_name, int column_type, int column_length, int column_position);
        int getTableID(const std::string &tableName);
        RC getHistoricalAttributes(const std::string &tableName, std::vector<AttrSort> &histAttrs);
        void expandData(const std::vector<AttrSort> &hist, const void *inData, void *outData);
        void contractData(const std::vector<AttrSort> &hist, const void *inData, void *outData);
    };

} // namespace PeterDB

#endif // _rm_h_