#include "src/include/rm.h"
#include <cstring>
#include <algorithm>
#include <cmath>

namespace PeterDB{
    RelationManager &RelationManager::instance(){
        static RelationManager _relation_manager = RelationManager();
        return _relation_manager;
    }

    RelationManager::RelationManager() : rbfm(RecordBasedFileManager::instance()){
        tables_attrs.push_back({"table-id", TypeInt, 4});
        tables_attrs.push_back({"table-name", TypeVarChar, 50});
        tables_attrs.push_back({"file-name", TypeVarChar, 50});
        columns_attrs.push_back({"table-id", TypeInt, 4});
        columns_attrs.push_back({"column-name", TypeVarChar, 50});
        columns_attrs.push_back({"column-type", TypeInt, 4});
        columns_attrs.push_back({"column-length", TypeInt, 4});
        columns_attrs.push_back({"column-position", TypeInt, 4});
    }

    RelationManager::~RelationManager() = default;
    RelationManager::RelationManager(const RelationManager &) : rbfm(RecordBasedFileManager::instance()){
        
    }
    RelationManager &RelationManager::operator=(const RelationManager &){
        return *this;
    }

    static RC handleIndexEntries(RelationManager *rm, const std::string &tableName, const void *data, const RID &rid, bool isInsert) {
        RecordBasedFileManager &rbfm = RecordBasedFileManager::instance();
        std::string indexTableName = tableName + "Indices";
        FileHandle ixTblFh;
        // If the indices tracking file doesn't exist, there are no indexes to update
        if (rbfm.openFile(indexTableName, ixTblFh) != 0) return 0; 

        std::vector<Attribute> attrs;
        rm->getAttributes(tableName, attrs);

        RBFM_ScanIterator ixIter;
        std::vector<std::string> ixProj = {"attr-name"};
        if (rbfm.scan(ixTblFh, Index_Descriptor, "", NO_OP, nullptr, ixProj, ixIter) == 0) {
            RID ixRid; 
            char ixData[PAGE_SIZE];
            IndexManager &ixm = IndexManager::instance();
            
            while (ixIter.getNextRecord(ixRid, ixData) != RBFM_EOF) {
                int offset = 1; // Skip null indicator
                int nameLen; 
                memcpy(&nameLen, ixData + offset, 4); offset += 4;
                std::string attrName(ixData + offset, nameLen);
                
                // Find matching attribute in the schema
                int attrIdx = -1;
                for (int i = 0; i < (int)attrs.size(); ++i) {
                    if (attrs[i].name == attrName) { attrIdx = i; break; }
                }
                if (attrIdx == -1) continue;
                
                // If the attribute is NULL in this tuple, skip index insertion/deletion
                const unsigned char *nulls = (const unsigned char *)data;
                if (nulls[attrIdx / 8] & (1 << (7 - (attrIdx % 8)))) continue; 
                
                // Calculate offset in the API-formatted data to extract the key
                int dataOffset = ceil(attrs.size() / 8.0);
                for (int i = 0; i < attrIdx; ++i) {
                    if (!(nulls[i / 8] & (1 << (7 - (i % 8))))) {
                        if (attrs[i].type == TypeVarChar) {
                            int len; memcpy(&len, (char*)data + dataOffset, 4);
                            dataOffset += 4 + len;
                        } else {
                            dataOffset += 4;
                        }
                    }
                }
                
                char key[PAGE_SIZE];
                if (attrs[attrIdx].type == TypeVarChar) {
                    int keyLen; memcpy(&keyLen, (char*)data + dataOffset, 4);
                    memcpy(key, (char*)data + dataOffset, 4 + keyLen);
                } else {
                    memcpy(key, (char*)data + dataOffset, 4);
                }
                
                // Sync with the B+ tree
                std::string idxFile = tableName + "_" + attrName + ".idx";
                IXFileHandle ixHandle;
                if (ixm.openFile(idxFile, ixHandle) == 0) {
                    if (isInsert) {
                        ixm.insertEntry(ixHandle, attrs[attrIdx], key, rid);
                    } else {
                        ixm.deleteEntry(ixHandle, attrs[attrIdx], key, rid);
                    }
                    ixm.closeFile(ixHandle);
                }
            }
            ixIter.close();
        }
        rbfm.closeFile(ixTblFh);
        return 0;
    }

    RC RelationManager::insertTablesRecord(FileHandle &fh, int table_id, const std::string &table_name, const std::string &file_name){
        char buffer[PAGE_SIZE];
        int offset = 0;
        buffer[offset++]= 0;
        memcpy(buffer + offset, &table_id, 4); 
        offset+= 4;
        int name_len=table_name.length();
        memcpy(buffer + offset, &name_len, 4); 
        offset += 4;
        memcpy(buffer+offset, table_name.c_str(), name_len); 
        offset += name_len;
        int file_len = file_name.length();
        memcpy(buffer+offset, &file_len, 4); 
        offset += 4;
        memcpy(buffer + offset, file_name.c_str(), file_len); 
        offset += file_len;
        RID rid;
        return rbfm.insertRecord(fh,tables_attrs,buffer,rid);
    }

    RC RelationManager::insertColumnsRecord(FileHandle &fh, int table_id, const std::string &column_name, int column_type, int column_length, int column_position){
        char buffer[PAGE_SIZE];
        int offset= 0;
        buffer[offset++]= 0;
        memcpy(buffer + offset, &table_id, 4); offset += 4;
        int name_len = column_name.length();
        memcpy(buffer+offset, &name_len, 4); offset += 4;
        memcpy(buffer+offset, column_name.c_str(), name_len); offset += name_len;
        memcpy(buffer+ offset, &column_type, 4); offset += 4;
        memcpy(buffer+ offset, &column_length, 4); offset += 4;
        memcpy(buffer+ offset, &column_position, 4); offset += 4;
        RID rid;
        return rbfm.insertRecord(fh, columns_attrs, buffer, rid);
    }

    int RelationManager::getTableID(const std::string &tableName){
        FileHandle fh;
        if(rbfm.openFile("Tables", fh) != 0){
            return -1;
        }

        RBFM_ScanIterator rbfm_iter;
        std::vector<std::string> proj_attrs={"table-id"};
        int name_len= tableName.length();
        char value[PAGE_SIZE];
        memcpy(value,&name_len, 4);
        memcpy(value+4, tableName.c_str(), name_len);

        if(rbfm.scan(fh, tables_attrs, "table-name", EQ_OP, value, proj_attrs, rbfm_iter) != 0){
            rbfm.closeFile(fh); 
            return -1;
        }

        RID rid; char data[PAGE_SIZE]; 
        int table_id = -1;
        if(rbfm_iter.getNextRecord(rid, data) != RBFM_EOF){
            memcpy(&table_id, data + 1, 4);
        }
        rbfm_iter.close();
        rbfm.closeFile(fh);
        return table_id;
    }

    RC RelationManager::createCatalog(){
        if(rbfm.createFile("Tables") != 0) return -1;
        if(rbfm.createFile("Columns") != 0) return -1;
        FileHandle fh_t, fh_c;
        rbfm.openFile("Tables", fh_t);
        rbfm.openFile("Columns", fh_c);

        insertTablesRecord(fh_t, 1, "Tables", "Tables");
        insertTablesRecord(fh_t, 2, "Columns", "Columns");

        int pos = 1;
        for(const auto &attr : tables_attrs) insertColumnsRecord(fh_c, 1, attr.name, attr.type, attr.length, pos++);
        pos = 1;
        for(const auto &attr : columns_attrs) insertColumnsRecord(fh_c, 2, attr.name, attr.type, attr.length, pos++);

        rbfm.closeFile(fh_t);
        rbfm.closeFile(fh_c);
        return 0;
    }

    RC RelationManager::deleteCatalog(){
        if(rbfm.destroyFile("Tables") != 0) return -1;
        if(rbfm.destroyFile("Columns") != 0) return -1;
        return 0;
    }

    RC RelationManager::createTable(const std::string &tableName, const std::vector<Attribute> &attrs){
        if(tableName=="Tables"|| tableName == "Columns") 
            return -1;
        FileHandle fh_t;
        if(rbfm.openFile("Tables", fh_t) != 0){
            return -1;
        }
        rbfm.destroyFile(tableName);
        if(rbfm.createFile(tableName) != 0){
            rbfm.closeFile(fh_t); 
            return -1;
        }

        int max_id = 0;
        RBFM_ScanIterator rbfm_iter;
        std::vector<std::string> proj_attrs ={"table-id"};
        if(rbfm.scan(fh_t, tables_attrs, "", NO_OP, nullptr, proj_attrs, rbfm_iter) == 0){
            RID rid; char data[PAGE_SIZE];
            while(rbfm_iter.getNextRecord(rid, data) != RBFM_EOF){
                int id; memcpy(&id, data + 1, 4);
                if(id > max_id) 
                    max_id = id;
            }
            rbfm_iter.close();
        }

        int new_id = max_id + 1;
        insertTablesRecord(fh_t, new_id, tableName, tableName);
        rbfm.closeFile(fh_t);

        FileHandle fh_c;
        if(rbfm.openFile("Columns", fh_c) != 0){
            return -1;
        }
        int pos= 1;
        for(const auto &attr : attrs){
            insertColumnsRecord(fh_c, new_id, attr.name, attr.type, attr.length, pos++);
        }
        rbfm.closeFile(fh_c);
        return 0;
    }

    RC RelationManager::deleteTable(const std::string &tableName){
        if(tableName=="Tables" || tableName=="Columns"){
            return -1;
        }
        int table_id = getTableID(tableName);
        if(table_id < 0) return -1;

        // ── Destroy all index files tracked for this table ────────────────
        std::string indexTableName = tableName + "Indices";   // inline, no helper needed
        FileHandle ixTblFh;
        if(rbfm.openFile(indexTableName, ixTblFh) == 0) {
            RBFM_ScanIterator ixIter;
            std::vector<std::string> ixProj = {"attr-name"};
            if(rbfm.scan(ixTblFh, Index_Descriptor, "", NO_OP, nullptr, ixProj, ixIter) == 0) {
                RID rid; char data[PAGE_SIZE];
                IndexManager &ixm = IndexManager::instance();
                while(ixIter.getNextRecord(rid, data) != RBFM_EOF) {
                    int offset = 1;  // skip null indicator byte
                    int nameLen; memcpy(&nameLen, data + offset, 4); offset += 4;
                    std::string attrName(data + offset, nameLen);
                    std::string idxFile = tableName + "_" + attrName + ".idx";  // inline
                    ixm.destroyFile(idxFile);
                }
                ixIter.close();
            }
            rbfm.closeFile(ixTblFh);
            rbfm.destroyFile(indexTableName);
        }
        // ─────────────────────────────────────────────────────────────────

        // Delete the table's row from Tables
        FileHandle fh_t;
        if(rbfm.openFile("Tables", fh_t) == 0){
            RBFM_ScanIterator rbfm_iter;
            std::vector<std::string> proj_attrs ={"table-id"};
            int name_len = tableName.length(); char value[PAGE_SIZE];
            memcpy(value, &name_len, 4); memcpy(value + 4, tableName.c_str(), name_len);
            if(rbfm.scan(fh_t, tables_attrs, "table-name", EQ_OP, value, proj_attrs, rbfm_iter) == 0){
                RID rid; char data[PAGE_SIZE];
                if(rbfm_iter.getNextRecord(rid, data) != RBFM_EOF) 
                    rbfm.deleteRecord(fh_t, tables_attrs, rid);
                rbfm_iter.close();
            }
            rbfm.closeFile(fh_t);
        }

        // Delete all column rows for this table from Columns
        FileHandle fh_c;
        if(rbfm.openFile("Columns", fh_c) == 0){
            RBFM_ScanIterator rbfm_iter;
            std::vector<std::string> proj_attrs ={"table-id"};
            if(rbfm.scan(fh_c, columns_attrs, "table-id", EQ_OP, &table_id, proj_attrs, rbfm_iter) == 0){
                RID rid; char data[PAGE_SIZE];
                while(rbfm_iter.getNextRecord(rid, data) != RBFM_EOF) 
                    rbfm.deleteRecord(fh_c, columns_attrs, rid);
                rbfm_iter.close();
            }
            rbfm.closeFile(fh_c);
        }
        return rbfm.destroyFile(tableName);
    }

    RC RelationManager::getHistoricalAttributes(const std::string &tableName, std::vector<AttrSort> &histAttrs){
        int table_id = getTableID(tableName);
        if(table_id < 0) 
            return -1;
        FileHandle fh_c;
        if(rbfm.openFile("Columns", fh_c) != 0){
            return -1;
        }

        RBFM_ScanIterator rbfm_iter;
        std::vector<std::string> proj_attrs ={"column-name", "column-type", "column-length", "column-position"};
        if(rbfm.scan(fh_c, columns_attrs, "table-id", EQ_OP, &table_id, proj_attrs, rbfm_iter) != 0){
            rbfm.closeFile(fh_c); return -1;
        }

        RID rid; 
        char data[PAGE_SIZE];
        histAttrs.clear();
        while(rbfm_iter.getNextRecord(rid, data) != RBFM_EOF){
            int offset = 1; Attribute attr;
            int name_len; memcpy(&name_len, data + offset, 4); offset += 4;
            attr.name = std::string(data + offset, name_len); offset += name_len;
            int type; memcpy(&type, data + offset, 4); offset += 4;
            attr.type =(AttrType)type;
            int len; memcpy(&len, data + offset, 4); offset += 4;
            attr.length= len;
            int pos; memcpy(&pos,data + offset, 4);
            histAttrs.push_back({abs(pos), attr, pos > 0});
        }
        rbfm_iter.close(); 
        rbfm.closeFile(fh_c);
        std::sort(histAttrs.begin(),histAttrs.end());
        return 0;
    }

    RC RelationManager::getAttributes(const std::string &tableName, std::vector<Attribute> &attrs){
        std::vector<AttrSort> hist;
        if(getHistoricalAttributes(tableName, hist)!= 0){
            return -1;
        }
        attrs.clear();
        for(const auto &h : hist){
            if(h.active){
                attrs.push_back(h.attr);
            }
        }
        return 0;
    }

    void RelationManager::expandData(const std::vector<AttrSort> &hist, const void *inData, void *outData){
        int activeCount = 0;
        for(const auto &h : hist) if(h.active) activeCount++;
        int inNullSize =(activeCount + 7)/ 8;
        int outNullSize=(hist.size() + 7)/ 8;

        const unsigned char *inNull =(const unsigned char *)inData;
        unsigned char *outNull=(unsigned char *)outData;
        memset(outNull, 0, outNullSize); // Safely zero pad everything

        const char *inPtr=(const char *)inData + inNullSize;
        char *outPtr =(char *)outData + outNullSize;
        int activeIdx = 0;

        for(size_t i = 0; i<hist.size(); i++){
            if(hist[i].active){
                bool isNull = inNull[activeIdx / 8] &(1 <<(7 -(activeIdx % 8)));
                if(isNull){
                    outNull[i / 8] |=(1 <<(7 -(i % 8)));
                }else{
                    if(hist[i].attr.type == TypeVarChar){
                        int len = 0;
                        memcpy(&len, inPtr, 4);
                        memcpy(outPtr, inPtr, 4 + len);
                        inPtr +=(4 + len); outPtr +=(4 + len);
                    }else{
                        memcpy(outPtr, inPtr, 4);
                        inPtr += 4; outPtr += 4;
                    }
                }
                activeIdx++;
            }else{
                outNull[i / 8] |=(1 <<(7 -(i % 8)));
            }
        }
    }

    void RelationManager::contractData(const std::vector<AttrSort> &hist, const void *inData, void *outData){
        int activeCount = 0;
        for(const auto &h : hist) if(h.active) activeCount++;
        int inNullSize =(hist.size() + 7) / 8;
        int outNullSize =(activeCount + 7) / 8;

        const unsigned char *inNull =(const unsigned char *)inData;
        unsigned char *outNull =(unsigned char *)outData;
        memset(outNull, 0, outNullSize);

        const char *inPtr =(const char *)inData + inNullSize;
        char *outPtr =(char *)outData + outNullSize;
        int activeIdx = 0;

        for(size_t i = 0; i < hist.size(); i++){
            bool isNull = inNull[i / 8] &(1 <<(7 -(i % 8)));
            if(hist[i].active){
                if(isNull){
                    outNull[activeIdx / 8] |=(1 <<(7 -(activeIdx % 8)));
                }else{
                    if(hist[i].attr.type == TypeVarChar){
                        int len = 0;
                        memcpy(&len, inPtr, 4);
                        memcpy(outPtr, inPtr, 4 + len);
                        inPtr +=(4 + len); outPtr +=(4 + len);
                    }else{
                        memcpy(outPtr, inPtr, 4);
                        inPtr += 4; outPtr += 4;
                    }
                }
                activeIdx++;
            }else{
                if(!isNull){
                    if(hist[i].attr.type == TypeVarChar){
                        int len = 0;
                        memcpy(&len, inPtr, 4);
                        inPtr +=(4 + len);
                    }else{
                        inPtr += 4;
                    }
                }
            }
        }
    }

    RC RelationManager::insertTuple(const std::string &tableName, const void *data, RID &rid){
        if(tableName == "Tables" || tableName == "Columns") {
            return -1;
        }
        FileHandle fh;
        if(rbfm.openFile(tableName, fh) != 0) {
            return -1;
        }
        std::vector<AttrSort> hist;
        if(getHistoricalAttributes(tableName, hist) != 0){
            rbfm.closeFile(fh);
            return -1;
        }

        char histData[PAGE_SIZE];
        expandData(hist, data, histData);
        std::vector<Attribute> fullAttrs;
        for(const auto &h : hist){
            Attribute a = h.attr;
            if(!h.active) a.name = "__DROPPED__" + a.name;
            fullAttrs.push_back(a);
        }

        RC rc = rbfm.insertRecord(fh, fullAttrs, histData, rid);
        rbfm.closeFile(fh);
        if (rc == 0) {
            handleIndexEntries(this, tableName, data, rid, true);
        }
        return rc;
    }

    RC RelationManager::deleteTuple(const std::string &tableName, const RID &rid){
        if(tableName == "Tables" || tableName == "Columns") 
            return -1;

        char oldData[PAGE_SIZE];
        if (readTuple(tableName, rid, oldData) == 0) {
            handleIndexEntries(this, tableName, oldData, rid, false);
        }

        FileHandle fh;
        if(rbfm.openFile(tableName, fh) != 0){
            return -1;
        }
        std::vector<AttrSort> hist;
        if(getHistoricalAttributes(tableName, hist) != 0){ rbfm.closeFile(fh); return -1; }

        std::vector<Attribute> fullAttrs;
        for(const auto &h : hist){
            Attribute a = h.attr;
            if(!h.active) a.name = "__DROPPED__" + a.name;
            fullAttrs.push_back(a);
        }

        RC rc = rbfm.deleteRecord(fh, fullAttrs, rid);
        rbfm.closeFile(fh);
        return rc;
    }

    RC RelationManager::updateTuple(const std::string &tableName, const void *data, const RID &rid){
        if(tableName == "Tables" || tableName == "Columns") return -1;

        // CRITICAL FIX: Read the old data first to remove the old keys from the index
        char oldData[PAGE_SIZE];
        if (readTuple(tableName, rid, oldData) == 0) {
            handleIndexEntries(this, tableName, oldData, rid, false);
        }

        FileHandle fh;
        if(rbfm.openFile(tableName, fh) != 0) return -1;
        std::vector<AttrSort> hist;
        if(getHistoricalAttributes(tableName, hist) != 0){ rbfm.closeFile(fh); return -1; }

        char histData[PAGE_SIZE];
        expandData(hist, data, histData);

        std::vector<Attribute> fullAttrs;
        for(const auto &h : hist){
            Attribute a = h.attr;
            if(!h.active) a.name = "__DROPPED__" + a.name;
            fullAttrs.push_back(a);
        }

        RC rc = rbfm.updateRecord(fh, fullAttrs, histData, rid);
        rbfm.closeFile(fh);

        // CRITICAL FIX: Add the newly updated data into the index
        if (rc == 0) {
            handleIndexEntries(this, tableName, data, rid, true);
        }
        return rc;
    }

    RC RelationManager::readTuple(const std::string &tableName, const RID &rid, void *data){
        FileHandle fh;
        if(rbfm.openFile(tableName, fh) != 0) {
            return -1;
        }
        std::vector<AttrSort> hist;
        if(getHistoricalAttributes(tableName, hist) != 0) {
            rbfm.closeFile(fh);
            return -1;
        }

        std::vector<Attribute> fullAttrs;
        for(const auto &h : hist){
            Attribute a = h.attr;
            if(!h.active) a.name = "__DROPPED__" + a.name;
            fullAttrs.push_back(a);
        }

        char histData[PAGE_SIZE];
        RC rc = rbfm.readRecord(fh, fullAttrs, rid, histData);
        if(rc == 0) {
            contractData(hist, histData, data);
        }

        rbfm.closeFile(fh);
        return rc;
    }

    RC RelationManager::printTuple(const std::vector<Attribute> &attrs, const void *data, std::ostream &stream){
        return rbfm.printRecord(attrs, data, stream);
    }

    RC RelationManager::readAttribute(const std::string &tableName, const RID &rid, const std::string &attributeName, void *data){
        std::vector<Attribute> activeAttrs;
        if(getAttributes(tableName, activeAttrs) != 0) {
            return -1;
        }
        bool isActive = false;
        for(const auto &a : activeAttrs){
            if(a.name == attributeName) {
                isActive = true;
                break;
            }
        }
        if(!isActive)
            return -1;

        FileHandle fh;
        if(rbfm.openFile(tableName, fh) != 0)
            return -1;
        std::vector<AttrSort> hist;
        if(getHistoricalAttributes(tableName, hist) != 0){
            rbfm.closeFile(fh);
            return -1;
        }

        std::vector<Attribute> fullAttrs;
        for(const auto &h : hist){
            Attribute a = h.attr;
            if(!h.active) a.name = "__DROPPED__" + a.name;
            fullAttrs.push_back(a);
        }

        RC rc = rbfm.readAttribute(fh, fullAttrs, rid, attributeName, data);
        rbfm.closeFile(fh);
        return rc;
    }

    RC RelationManager::scan(const std::string &tableName, const std::string &conditionAttribute, const CompOp compOp, const void *value, const std::vector<std::string> &attributeNames, RM_ScanIterator &rm_ScanIterator){
        if(rbfm.openFile(tableName, rm_ScanIterator.fh) != 0) {
            return -1;
        }
        std::vector<AttrSort> hist;
        if(getHistoricalAttributes(tableName, hist) != 0) {
            rbfm.closeFile(rm_ScanIterator.fh);
            return -1;
        }

        std::vector<Attribute> fullAttrs;
        for(const auto &h : hist){
            Attribute a = h.attr;
            if(!h.active) a.name = "__DROPPED__" + a.name;
            fullAttrs.push_back(a);
        }

        return rbfm.scan(rm_ScanIterator.fh, fullAttrs, conditionAttribute, compOp, value, attributeNames, rm_ScanIterator.rbfm_iter);
    }

    void RelationManager::buildIndexTuple(int id, const std::string &tableName, const std::string &attrName, char *tuple) {
        unsigned tableNameSize = tableName.size();
        unsigned attrNameSize = attrName.size();
        char nullpart = 0;
        auto offset = 0;

        memcpy(tuple+offset, &nullpart, 1);
        offset+=1;
        memcpy(tuple+offset, &id, sizeof(int));
        offset+=sizeof(int);
        memcpy(tuple+offset, &tableNameSize, sizeof(int));
        offset+=sizeof(int);
        memcpy(tuple+offset, tableName.c_str(), tableNameSize);
        offset+=tableNameSize;
        memcpy(tuple+offset, &attrNameSize, sizeof(int));
        offset+=sizeof(int);
        memcpy(tuple+offset, attrName.c_str(), attrNameSize);
    }

    RC RM_ScanIterator::getNextTuple(RID &rid, void *data){
        return rbfm_iter.getNextRecord(rid, data);
    }

    RC RM_ScanIterator::close(){
        rbfm_iter.close();
        RecordBasedFileManager::instance().closeFile(fh);
        return 0;
    }

    RC RelationManager::dropAttribute(const std::string &tableName, const std::string &attributeName){
        int table_id = getTableID(tableName);
        if(table_id < 0) 
            return -1;
        FileHandle fh_c;
        if(rbfm.openFile("Columns", fh_c) != 0){
            return -1;
        }

        RBFM_ScanIterator iter;
        std::vector<std::string> proj ={"table-id", "column-name", "column-type", "column-length", "column-position"};

        int name_len = attributeName.length();
        char value[PAGE_SIZE];
        memcpy(value, &name_len, 4);
        memcpy(value + 4, attributeName.c_str(), name_len);

        if(rbfm.scan(fh_c, columns_attrs, "column-name", EQ_OP, value, proj, iter) != 0){
            rbfm.closeFile(fh_c);
            return -1;
        }

        RID rid; char data[PAGE_SIZE]; bool found = false;
        while(iter.getNextRecord(rid, data) != RBFM_EOF){
            int offset = 1;
            int tid; memcpy(&tid, data + offset, 4); 
            offset += 4;
            if(tid != table_id) 
                continue;

            int nlen; memcpy(&nlen, data + offset, 4); 
            offset += 4;
            std::string cname(data + offset, nlen); offset += nlen;

            int type, clen, pos;
            memcpy(&type, data + offset, 4); offset += 4;
            memcpy(&clen, data + offset, 4); offset += 4;
            memcpy(&pos, data + offset, 4);

            if(pos > 0){
                pos = -pos;
                char upd[PAGE_SIZE]; int upOff = 0;
                upd[upOff++] = 0;
                memcpy(upd + upOff, &tid, 4); upOff += 4;
                memcpy(upd + upOff, &nlen, 4); upOff += 4;
                memcpy(upd + upOff, cname.c_str(), nlen); 
                upOff += nlen;
                memcpy(upd + upOff, &type, 4); upOff += 4;
                memcpy(upd + upOff, &clen, 4); upOff += 4;
                memcpy(upd + upOff, &pos, 4); upOff += 4;
                rbfm.updateRecord(fh_c, columns_attrs, upd, rid);
                found = true;
                break;
            }
        }
        iter.close(); 
        rbfm.closeFile(fh_c);
        return found ? 0 : -1;
    }

    RC RelationManager::addAttribute(const std::string &tableName, const Attribute &attr){
        int table_id = getTableID(tableName);
        if(table_id < 0) return -1;
        std::vector<AttrSort> hist;
        if(getHistoricalAttributes(tableName, hist) != 0) {
            return -1;
        }

        FileHandle fh_c;
        if(rbfm.openFile("Columns", fh_c) != 0)
            return -1;
        int new_pos = hist.size() + 1;
        RC rc = insertColumnsRecord(fh_c, table_id, attr.name, attr.type, attr.length, new_pos);
        rbfm.closeFile(fh_c);
        return rc;
    }

    static std::string getIndexName(const std::string &tableName, const std::string &attrName) {
        return tableName + "_" + attrName + ".idx";
    }

    static std::string getIndexTableName(const std::string &tableName) {
        return tableName+"Indices";
    }

    static std::string createIndexFile(const std::string &fileName, const std::string &attribName){
        return fileName+'_'+attribName+".idx";
    }
    
    bool RelationManager::containAttribute(const std::string &tableName, const std::string &attrbuteName) {
        std::vector<Attribute> attrs;
        getAttributes(tableName, attrs);
        for(int i=0;i<attrs.size();i++){
            if(attrs.at(i).name==attrbuteName){
                return true;
            }
        }
        return false;
    }

    RC RelationManager::createIndex(const std::string &tableName, const std::string &attributeName){

        if(!containAttribute(tableName, attributeName)){
            std::cout<< "No such attribute in "<< tableName << std::endl;
            return -1;
        }
        // Create instance for the RBFM & the Index Manager
        RecordBasedFileManager &rbfm = RecordBasedFileManager::instance();
        IndexManager &ixm= IndexManager::instance();

        std::string ixFileName = createIndexFile(tableName,attributeName) ;
        
        // CRITICAL FIX: Destroy leftover index files from previous tests
        ixm.destroyFile(ixFileName); 
        ixm.createFile(ixFileName);

        IXFileHandle ixFileHandle;
        ixm.openFile(ixFileName,ixFileHandle);


        RM_ScanIterator iter;
        std::vector <Attribute> attrs;
        getAttributes(tableName,attrs);
        Attribute attribute;
        for(int i = 0; i < attrs.size(); i++){
            if(attrs[i].name == attributeName){
                attribute = attrs[i];
                break;
            }
        }
        
        FileHandle handle;
        std::string indexTableName = getIndexTableName(tableName);
        if(rbfm.openFile(indexTableName, handle)!=0){
            rbfm.createFile(indexTableName);
            rbfm.openFile(indexTableName, handle);
        }

        RID rid;
        char* indexTuple = new char [INDEX_TUPLE_SIZE];
        memset(indexTuple, 0, INDEX_TUPLE_SIZE);
        buildIndexTuple(getTableID(tableName), tableName, attributeName, indexTuple);
        rbfm.insertRecord(handle, Index_Descriptor, indexTuple, rid);

        std::vector<std::string> attrNames;
        attrNames.push_back(attribute.name);
        scan(tableName, "", NO_OP, NULL, attrNames, iter);

        char* data = new char [PAGE_SIZE];
        memset(data, 0, PAGE_SIZE);
        char* key = new char [PAGE_SIZE];
        while(iter.getNextTuple(rid, data) != RM_EOF){
            memset(key, 0, PAGE_SIZE);
            int keyLength = attribute.length + sizeof(int);
            memcpy(key, data + sizeof(char), keyLength);
            ixm.insertEntry(ixFileHandle, attribute, key, rid);
        }

        delete [] data;
        delete [] key;
        delete [] indexTuple;
        ixm.closeFile(ixFileHandle);
        iter.close();
        return 0;

    }

    RC RelationManager::destroyIndex(const std::string &tableName, const std::string &attributeName){
        if(!containAttribute(tableName, attributeName)){
        return -1;
        }
        // Destroy the .idx file itself
        std::string indexName = tableName + "_" + attributeName + ".idx";
        IndexManager::instance().destroyFile(indexName);

        // Remove only this attribute's record from the tracking file
        std::string indexTableName = tableName + "Indices";
        FileHandle fh;
        if(rbfm.openFile(indexTableName, fh) != 0) return 0; // already gone, that's fine

        int attrNameLen = attributeName.length();
        char value[PAGE_SIZE];
        memcpy(value, &attrNameLen, 4);
        memcpy(value + 4, attributeName.c_str(), attrNameLen);

        RBFM_ScanIterator iter;
        std::vector<std::string> proj = {"attr-name"};
        if(rbfm.scan(fh, Index_Descriptor, "attr-name", EQ_OP, value, proj, iter) == 0){
            RID rid; char data[PAGE_SIZE];
            if(iter.getNextRecord(rid, data) != RBFM_EOF){
                rbfm.deleteRecord(fh, Index_Descriptor, rid);
            }
            iter.close();
        }
        rbfm.closeFile(fh);
        return 0;
    }

    RC RelationManager::indexScan(const std::string &tableName, const std::string &attributeName, const void *lowKey, const void *highKey, bool lowKeyInclusive, bool highKeyInclusive, RM_IndexScanIterator &rm_IndexScanIterator){
        std::vector<Attribute> attrs;
        getAttributes(tableName, attrs);

        Attribute targetAttr;
        for(auto attr : attrs) {
            if(attr.name == attributeName) {
                targetAttr = attr;
            }
        }

        IndexManager &indexManager = IndexManager::instance();
        std::string indexFileName = getIndexName(tableName, attributeName);
        indexManager.openFile(indexFileName, rm_IndexScanIterator.ixFileHandle);
        indexManager.scan(rm_IndexScanIterator.ixFileHandle, targetAttr, lowKey, highKey, lowKeyInclusive, highKeyInclusive, rm_IndexScanIterator.iter);
        return 0;
    }

    RC RM_IndexScanIterator::getNextEntry(RID &rid, void *key) {
        // Index scan iterator not implemented in this project skeleton.
        // Return RM_EOF to indicate no more entries / not supported.
        if(iter.getNextEntry(rid, key) != 0) {
            return RM_EOF;
        }
        return 0;
    }

    RC RM_IndexScanIterator::close() {
        // Nothing to clean up for the stub implementation.
        return iter.close();
    }

} // namespace PeterDB