#include "src/include/rbfm.h"
#include<vector>
#include<climits>
#include<string>
#include <iostream>
#include <stdio.h>
#include <math.h>
#include <stdlib.h> 
#include <string.h>
#include <cstdio>
#include <cassert>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

#define Bit_size2 sizeof(unsigned short)
#define Bit_size_int  sizeof(int)
#define Bit_size_float sizeof(float)
#define SLOT_SIZE 2*Bit_size2

namespace PeterDB {
    RecordBasedFileManager &RecordBasedFileManager::instance() {
        static RecordBasedFileManager _rbf_manager = RecordBasedFileManager();
        return _rbf_manager;
    }

    RecordBasedFileManager::RecordBasedFileManager() = default;

    RecordBasedFileManager::~RecordBasedFileManager() = default;

    RecordBasedFileManager::RecordBasedFileManager(const RecordBasedFileManager &) = default;

    RecordBasedFileManager &RecordBasedFileManager::operator=(const RecordBasedFileManager &) = default;

    PagedFileManager &pfm  = PagedFileManager::instance();

    PeterDB::Record* createRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor,const void *data){
        // Creates a Record with the following
        //typedef struct Record{
        //     short attribCount;
        //     int dataoffset;
        //     char nullIndicatorArray[];

        //     Record(int i): attribCount(i), nullIndicatorArray(ceil(attribCount/8.0)){}
        // }Record;
        // See HOW TO LOAD THE VALUES
        int numAttrib=recordDescriptor.size();
        Record *p= new Record(numAttrib);
        
        // Iterate through the numberOfNullAttribBytes to find the values that are NULL
        memcpy(p->nullIndicatorArray,(char *) data + p->dataoffset,p->nullIndicatorSize);
        // Copied the null bits successfully 

        // Data offset to be set after the nullIndicator Array
        // TO DO
        
        // Count nonnull in the nullIndicatorArray
        short nullBit,nonNull =0;
        for(int i =0; i<numAttrib;i++){
            nullBit= p->nullIndicatorArray[i/8] & (1<<(8-i-i%8));
            if(nullBit==0){nonNull++;}
        }

        // Final meta Size of Record
        // nullIndicatorSize = bytes to offset
        p->totalSize += Bit_size2 + p->nullIndicatorSize + nonNull * Bit_size2;
        
        // Calculate the size of types required
        int dataPointer = p->nullIndicatorSize;
        for (int i = 0; i < p->attribCount; i++) {
            nullBit = p->nullIndicatorArray[i / 8] & (1 << (8 - 1 - i % 8));
            if (nullBit == 0) {
                AttrType type = recordDescriptor[i].type;
                switch(type){
                    case TypeInt:
                        dataPointer += sizeof(int);
                        p->totalSize += sizeof(int);
                        break;
                    case TypeReal:
                        dataPointer += sizeof(float);
                        p->totalSize += sizeof(float);
                        break;
                    case TypeVarChar:
                        int strLen;
                        memcpy(&strLen, (char *) data + dataPointer, sizeof(int));
                        dataPointer += sizeof(int) + strLen;
                        p->totalSize += strLen;
                        break;
                }
            }
        }

        // Push record items
        memcpy(p->record+p->offset,&p->attribCount,Bit_size2);
        p->offset+=Bit_size2;
        memcpy(p->record+p->offset,(char *)p->nullIndicatorArray,p->nullIndicatorSize);
        p->offset+=p->nullIndicatorSize;

        p->fieldoffset = p->offset + nonNull * Bit_size2;

        for (int i = 0; i < recordDescriptor.size(); i++) {
            nullBit = p->nullIndicatorArray[i / 8] & (1 << (8 - 1 - i % 8));
            if (nullBit == 0) {
                AttrType type = recordDescriptor[i].type;
                switch(type) {
                case(TypeInt):
                    memcpy(p->record + p->fieldoffset, (char *) data + p->dataoffset, sizeof(int));
                    p->fieldoffset += sizeof(int);
                    p->dataoffset += sizeof(int);
                    break;
                case(TypeReal):
                    memcpy(p->record + p->fieldoffset, (char *) data + p->dataoffset, sizeof(float));
                    p->fieldoffset += sizeof(float);
                    p->dataoffset += sizeof(float);
                    break;
                case(TypeVarChar):
                    int strLen;
                    memcpy(&strLen, (char *) data + p->dataoffset, sizeof(int));
                    p->dataoffset += sizeof(int);
                    memcpy(p->record + p->fieldoffset, (char *) data + p->dataoffset, strLen);
                    p->fieldoffset += strLen;
                    p->dataoffset += strLen;
                    break;
                }
                memcpy(p->record + p->offset, &p->fieldoffset, Bit_size2);
                p->dataoffset += Bit_size2;
            }
        }

        return p;
    }

    RC RecordBasedFileManager::createFile(const std::string &fileName) {
        PeterDB::PagedFileManager &pfm = PeterDB::PagedFileManager::instance();
        return pfm.createFile(fileName);
    }

    RC RecordBasedFileManager::destroyFile(const std::string &fileName) {
        PeterDB::PagedFileManager &pfm = PeterDB::PagedFileManager::instance();
        return pfm.destroyFile(fileName.c_str());
    }

    RC RecordBasedFileManager::openFile(const std::string &fileName, FileHandle &fileHandle) {
        PeterDB::PagedFileManager &pfm = PeterDB::PagedFileManager::instance();
        return pfm.openFile(fileName.c_str(), fileHandle);
    }

    RC RecordBasedFileManager::closeFile(FileHandle &fileHandle) {
        PeterDB::PagedFileManager &pfm = PeterDB::PagedFileManager::instance();
        return pfm.closeFile(fileHandle);
    }

    RC RecordBasedFileManager::insertRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor,const void *data, RID &rid) {
        Record *record_pointer = createRecord(fileHandle,recordDescriptor,data);
        
        int numPages=fileHandle.getNumberOfPages();
        if(numPages>0){
            // Insert record in current page
            RC status = insertRecordInPage(fileHandle,recordDescriptor,numPages-1,rid,record_pointer);

            if(status == -1){
                // Skipping 0th page that has stats of the file
                for(int i=1;i<numPages-1;i++){
                    // Insert pages from to n-1
                    status= insertRecordInPage(fileHandle,recordDescriptor,i,rid,record_pointer);
                    if(status==0){
                        // Inserted so delete the record object
                        if(record_pointer->record!=nullptr){
                            delete record_pointer;
                            return 0;
                        }
                    }
                }
            }else{
                // Insert in new page
                status = inserRecordNewPage(fileHandle,recordDescriptor,rid,record_pointer);
                if(status ==0 ){
                    if(record_pointer->record!=nullptr) {
                        delete record_pointer;
                        return 0;
                    }
                }else{
                    delete record_pointer;
                    return -1;
                }
            }
        }else{
                RC status = inserRecordNewPage(fileHandle,recordDescriptor,rid,record_pointer);
                if(status ==0 ){
                    if(record_pointer->record!=nullptr) {
                        delete record_pointer;
                        return 0;
                    }
                }else{
                    delete record_pointer;
                    return -1;
                } 
        }
    }

    RC RecordBasedFileManager::readRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor,
                                          const RID &rid, void *data) {
        char *page_data = new char[PAGE_SIZE];
        
        if(fileHandle.readPage(rid.pageNum,page_data)<0){
            perror("readRecord");
            fprintf(stderr,"Page %d doesnt exist",rid.pageNum);
            return -1;
        }

        char first_slot; 
        char occupied_slots;
        resolveRID(&first_slot,&occupied_slots,page_data,rid);

        char *record_data=(char *)(page_data+ first_slot* SLOT_SIZE);
        memcpy((void *)data, record_data,getRecordLen(recordDescriptor,record_data));

        free(page_data);
        return 0;
    }

    RC RecordBasedFileManager::deleteRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor,
                                            const RID &rid) {
        return -1;
    }

    RC RecordBasedFileManager::printRecord(const std::vector<Attribute> &recordDescriptor, const void *data,
                                           std::ostream &out) {
      int offset = 0;

    int nullFieldsIndicatorActualSize = (int) ceil((double) recordDescriptor.size() / CHAR_BIT );
    unsigned char nullsIndicator[nullFieldsIndicatorActualSize];
    memcpy(nullsIndicator, data, (size_t) nullFieldsIndicatorActualSize);
    offset += nullFieldsIndicatorActualSize;

    bool first = true;
    int attr_index = 0;
    out << ""; // Start with empty

    for (Attribute i : recordDescriptor) {
        if (!first) {
            out << ", ";
        } else {
            first = false;
        }

        out << i.name << ": ";

        // Check if value is null
        int byte_index = attr_index / CHAR_BIT;
        int bit_index = attr_index % CHAR_BIT;
        bool isNull = (nullsIndicator[byte_index] & (1 << (7 - bit_index))) != 0;
        
        attr_index++;

        if (isNull) {
            out << "NULL";
            continue;
        }

        switch (i.type) {
            case TypeInt: {
                int intVal = 0;
                memcpy(&intVal, (char *) data + offset,Bit_size_int);
                offset +=Bit_size_int;
                out << intVal;
                break;
            }
            case TypeReal: {
                float val = 0;
                memcpy(&val, (char *) data + offset, Bit_size_float);
                offset += Bit_size_float;
                out << val;
                break;
            }
            case TypeVarChar: {
                //Get length of varchar
                int length = 0;
                memcpy(&length, (char *) data + offset,Bit_size_int);
                offset +=Bit_size_int;

                //Get actual value of varchar
                char val[length + 1];
                memcpy(val, (char *) data + offset, (size_t) length);
                val[length] = '\0';
                offset += length;
                out << val;
                break;
            }
        }
    }
    return 0;
    }    RC RecordBasedFileManager::updateRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor,
                                            const void *data, const RID &rid) {
        return -1;
    }

    RC RecordBasedFileManager::readAttribute(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor,
                                             const RID &rid, const std::string &attributeName, void *data) {
    
                                                return -1;
    }

    RC RecordBasedFileManager::scan(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor,
                                    const std::string &conditionAttribute, const CompOp compOp, const void *value,
                                    const std::vector<std::string> &attributeNames,
                                    RBFM_ScanIterator &rbfm_ScanIterator) {
        // RBFM_ScanIterator *ret = new RBFM_ScanIterator(&fileHandle,
        //                                            recordDescriptor,
        //                                            conditionAttribute,
        //                                            compOp,
        //                                            static_cast<const char *>(value),
        //                                            attributeNames);
        // rbfm_ScanIterator = *ret;
        return -1;
    }

    int getSlotTable(char *page,short &slotCount,short &slotSize){
    
        short finalSlotCount= slotCount+1;
        short freeSpace;

        if(slotCount  ==0 ){
            freeSpace = PAGE_SIZE;
        }else{
            memcpy(&freeSpace,page+PAGE_SIZE-Bit_size2,Bit_size2);
        }

        freeSpace-=slotSize;
        memcpy(page+PAGE_SIZE-Bit_size2,&freeSpace,Bit_size2);

        if(slotCount==0){
            short offset = 0, newFreeSpace = freeSpace - 4 * Bit_size2;
            memcpy(page + PAGE_SIZE - Bit_size2, &newFreeSpace, Bit_size2);
            memcpy(page + PAGE_SIZE - Bit_size2 * 3, &offset, Bit_size2);
            memcpy(page + PAGE_SIZE - Bit_size2 * 4, &slotSize, Bit_size2);
            memcpy(page + PAGE_SIZE - Bit_size2 * 2, &finalSlotCount, Bit_size2);
        }else{
            for(int i =0;i<slotCount;i++){
                short slotOffSet=0;
                memcpy(&slotOffSet,page+PAGE_SIZE-Bit_size2*(2*i+4)+Bit_size2,Bit_size2);
                if(slotOffSet==-1){
                    if(i<slotCount-1){
                        bool flag = false;
                        for (short j = i + 1; j < slotCount; j++) {
                            short nextSlotOffset = 0;
                            memcpy(&nextSlotOffset, page + PAGE_SIZE - Bit_size2 * (2 * j + 4) + Bit_size2,
                                    Bit_size2);
                            if (nextSlotOffset != -1) {
                                memcpy(page + PAGE_SIZE - Bit_size2 * (2 * i + 4) + Bit_size2, &nextSlotOffset,
                                        Bit_size2);
                                flag = true;
                                break;
                            }
                        }
                        if (!flag) {
                            if (i == 0) {
                                short offset = 0;
                                memcpy(page + PAGE_SIZE - Bit_size2 * 3, &offset, Bit_size2);
                                memcpy(page + PAGE_SIZE - Bit_size2 * 4, &slotSize, Bit_size2);
                            } else {
                                short previousOffset;
                                memcpy(&previousOffset, page + PAGE_SIZE - Bit_size2 * (2 * i + 2) + Bit_size2,
                                       Bit_size2);
                                short previousSize;
                                memcpy(&previousSize, page + PAGE_SIZE - Bit_size2 * (2 * i + 2), Bit_size2);
                                short newOffset = previousOffset + previousSize;
                                memcpy(page + PAGE_SIZE - Bit_size2 * (2 * i + 4) + Bit_size2, &newOffset,
                                       Bit_size2);
                                memcpy(page + PAGE_SIZE - Bit_size2 * (2 * i + 4), &slotSize, Bit_size2);
                            }
                        }else{
                            short previousOffset;
                            memcpy(&previousOffset, page + PAGE_SIZE - Bit_size2 * (2 * i + 2) + Bit_size2,
                                Bit_size2);
                            short previousSize;
                            memcpy(&previousSize, page + PAGE_SIZE - Bit_size2 * (2 * i + 2), Bit_size2);
                            short newOffset = previousOffset + previousSize;
                            memcpy(page + PAGE_SIZE - Bit_size2 * (2 * i + 4) + Bit_size2, &newOffset,
                                Bit_size2);
                            memcpy(page + PAGE_SIZE - Bit_size2 * (2 * i + 4), &slotSize, Bit_size2);
                        }
                    return i;
                }
            }
        }
        short previousOffset;
        memcpy(&previousOffset, page + PAGE_SIZE - Bit_size2 * (2 * slotCount + 2) + Bit_size2,
                Bit_size2);
        short previousSize;
        memcpy(&previousSize, page + PAGE_SIZE - Bit_size2 * (2 * slotCount + 2), Bit_size2);
        short newOffset = previousOffset + previousSize;
        memcpy(page + PAGE_SIZE - Bit_size2 * (2 * slotCount + 2) - Bit_size2, &newOffset, Bit_size2);
        memcpy(page + PAGE_SIZE - Bit_size2 * (2 * slotCount + 2) - Bit_size2 * 2, &slotSize,
                Bit_size2);
        memcpy(page + PAGE_SIZE - sizeof(short) * 2, &finalSlotCount, sizeof(short));
        freeSpace -= 2 * sizeof(short);//new directory
        memcpy(page + PAGE_SIZE - sizeof(short), &freeSpace, sizeof(short));
        }
        return slotCount;
    }

    RC RecordBasedFileManager::inserRecordNewPage(FileHandle& fileHandle,const std::vector<Attribute>& recordDescriptor, RID &rid,Record *record_pointer){
        
        short slotSize = record_pointer->totalSize;
        char * newPage= (char *) calloc(PAGE_SIZE,1);
        short slotCount=0;

        short targetSlot = getSlotTable(newPage,slotCount,slotSize);
        if(targetSlot!=0){
            if(newPage!=nullptr) free(newPage);
            return -1;
        }else{
            short offset;
            memcpy(newPage+offset, record_pointer->record,record_pointer->totalSize);

            RC status = fileHandle.appendPage(newPage);
            if(status==-1){
                if(newPage!=nullptr) free(newPage);
                return -1;
            }
            rid.pageNum=fileHandle.getNumberOfPages()-1;
            rid.slotNum=0;
            if(newPage!=nullptr) free(newPage);
            return 0;
        }
        
    }

    RC RecordBasedFileManager::insertRecordInPage(FileHandle& fileHandle,const std::vector<Attribute>& recordDescriptor, int pageID, RID &rid,Record *record_pointer){
        char *loadPage = (char *) calloc(PAGE_SIZE,1);
        // Load the page to memory
        RC status = fileHandle.readPage(pageID,loadPage);
        if(status ==-1 ){
            if(loadPage!=nullptr){free(loadPage);}
            return -1;
        }
        // Get free space
        short freespace;
        memcpy(&freespace,(char *)loadPage + PAGE_SIZE - Bit_size2, Bit_size2);

        short slotSize = record_pointer->totalSize;
        short needSpace = slotSize + Bit_size2*2;

        if(needSpace<=freespace){
            short slotCount;
            memcpy(&slotCount,loadPage+PAGE_SIZE-Bit_size2*2,Bit_size2);

            // Get targetSlot
            short targetSlot= getSlotTable(loadPage,slotCount,slotSize);
            short newSlotcount;
            memcpy(&newSlotcount,loadPage+PAGE_SIZE-Bit_size2*2,Bit_size2);
             
            // If the newSlotCount is same as old then we are using delted slot
            // STILL NOT CLEAR
            if(slotCount==newSlotcount){
                short targetOffset;
                memcpy(&targetOffset, loadPage + PAGE_SIZE - Bit_size2*(SLOT_SIZE *targetSlot+4)+ Bit_size2,Bit_size2);
                if(targetSlot<slotCount-1){
                    shiftSlots(targetOffset+slotSize,targetSlot+1,slotCount,loadPage);
                }
                memcpy(loadPage+targetOffset, record_pointer->record,record_pointer->totalSize);
            }else{
                short lastOffset;
                memcpy(&lastOffset, loadPage + PAGE_SIZE - Bit_size2 * (SLOT_SIZE * slotCount + 2) + Bit_size2,Bit_size2);
                short lastLength;
                memcpy(&lastLength, loadPage + PAGE_SIZE - Bit_size2 * (SLOT_SIZE * slotCount + 2), Bit_size2);
                short offset = lastOffset + lastLength;
                memcpy(loadPage + offset, record_pointer->record, record_pointer->totalSize);
            }

            // Flush the loaded page post modification
            status = fileHandle.writePage(pageID,loadPage);
            if(status == -1){
                if(loadPage!=nullptr) free(loadPage);
                return -1;
            }

            // Success writing update the directory
            rid.pageNum=pageID;
            rid.slotNum=targetSlot;
            if(loadPage!=nullptr) free(loadPage);
            return 0;
        }
        // No space available in given page
        return -1;
    }
} // namespace PeterDB

