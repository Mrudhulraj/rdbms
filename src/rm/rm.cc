#include "src/include/rm.h"
#include <cstring>
#include <algorithm>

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
        return rc;
    }

    RC RelationManager::deleteTuple(const std::string &tableName, const RID &rid){
        if(tableName == "Tables" || tableName == "Columns") 
            return -1;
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

    RC RelationManager::createIndex(const std::string &tableName, const std::string &attributeName){
        return -1;
    }
    RC RelationManager::destroyIndex(const std::string &tableName, const std::string &attributeName){
        return -1;
    }
    RC RelationManager::indexScan(const std::string &tableName, const std::string &attributeName, const void *lowKey, const void *highKey, bool lowKeyInclusive, bool highKeyInclusive, RM_IndexScanIterator &rm_IndexScanIterator){
        return -1;
    }
    RC RM_IndexScanIterator::getNextEntry(RID &rid, void *key) {
        // Index scan iterator not implemented in this project skeleton.
        // Return RM_EOF to indicate no more entries / not supported.
        return RM_EOF;
    }

    RC RM_IndexScanIterator::close() {
        // Nothing to clean up for the stub implementation.
        return 0;
}

} // namespace PeterDB