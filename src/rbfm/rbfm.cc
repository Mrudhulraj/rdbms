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
        p->dataoffset = p->nullIndicatorSize;
        // Copied the null bits successfully 

        // Data offset to be set after the nullIndicator Array
        // TO DO
        
        // Count nonnull in the nullIndicatorArray
        short nullBit,nonNull =0;
        for(int i =0; i<numAttrib;i++){
            nullBit= p->nullIndicatorArray[i/8] & (1<<(8-1-i%8));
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

        // Allocate memory for the actual record buffer now that we know totalSize
        p->record = new char[p->totalSize];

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
                p->offset += Bit_size2;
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
            if(status == 0){
                delete record_pointer;
                return 0;
            }

            // Skipping 0th page that has stats of the file
            for(int i=1;i<numPages-1;i++){
                status= insertRecordInPage(fileHandle,recordDescriptor,i,rid,record_pointer);
                if(status==0){
                    delete record_pointer;
                    return 0;
                }
            }

            // No space in any existing page, insert in a new page
            status = inserRecordNewPage(fileHandle,recordDescriptor,rid,record_pointer);
            if(status ==0 ){
                delete record_pointer;
                return 0;
            }
            delete record_pointer;
            return -1;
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
    return -1;
    }

    RC RecordBasedFileManager::readAttribute(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor, const RID &rid, const std::string &attributeName, void *data) {
        char *record = (char *) malloc(PAGE_SIZE); memset(record,0,PAGE_SIZE);
        RC status = readRecord(fileHandle, recordDescriptor, rid, record);
        if (status == -1) {
            if (record != nullptr) free(record);
            return -1;
        }
        int nullIndicatorSize = ceil(recordDescriptor.size() / 8.0);
        char *nullIndicator = (char *) malloc(nullIndicatorSize); memset(nullIndicator,0,nullIndicatorSize);
        memcpy(nullIndicator, record, nullIndicatorSize);
        short offset = nullIndicatorSize;
        for (int i = 0; i < recordDescriptor.size(); i++) {
            int nullBit = nullIndicator[i / 8] & (1 << (8 - 1 - i % 8));
            if (nullBit == 0) {
                AttrType type = recordDescriptor[i].type;
                std::string name = recordDescriptor[i].name;
                if (type == TypeInt) {
                    int readInt;
                    memcpy(&readInt, (char *) record + offset, sizeof(int));
                    //std::cout << "Reading attribute int: " << readInt << std::endl;
                    if (name == attributeName) {
                        memcpy((char *) data, (char *) record + offset, sizeof(int));
                        break;
                    }
                    offset += sizeof(int);
                } else if (type == TypeReal) {
                    int readReal;
                    memcpy(&readReal, (char *) record + offset, sizeof(float));
                    //std::cout << "Reading attribute real: " << readReal << std::endl;
                    if (name == attributeName) {
                        memcpy((char *) data, (char *) record + offset, sizeof(float));
                        break;
                    }
                    offset += sizeof(float);
                } else if (type == TypeVarChar) {
                    int strLen;
                    memcpy(&strLen, record + offset, sizeof(int));
                    if (name == attributeName) {
                        memcpy((char *) data, (char *) record + offset, sizeof(int) + strLen);
                        break;
                    }
                    offset += sizeof(int) + strLen;
                }
            }
            else {
                std::string name = recordDescriptor[i].name;
                if (name == attributeName) {
                    char null = -1;
                    memcpy((char *) data, &null, sizeof(char));
                    if (nullIndicator != nullptr) free(nullIndicator);
                    if (record != nullptr) free(record);
                    return 1;
                }
            }
        }
        if (nullIndicator != nullptr) free(nullIndicator);
        if (record != nullptr) free(record);
        return 0; 
    }

    RC RecordBasedFileManager::deleteRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor,const RID &rid) {
        char *page = (char *) malloc(PAGE_SIZE); memset(page,0,PAGE_SIZE);
        int pageNum = rid.pageNum;
        short slotNum = rid.slotNum;
        RC status = fileHandle.readPage(pageNum, page);
        short offset, size;
        memcpy(&offset, page + PAGE_SIZE - Bit_size2 * (slotNum * 2 + 2) - Bit_size2, Bit_size2);
        memcpy(&size, page + PAGE_SIZE - Bit_size2 * (slotNum * 2 + 4), Bit_size2);
        if (offset == -1) {
            if (page != nullptr) free(page);
            return -1;
        }
        short freeSpace, slotCount;
        memcpy(&freeSpace, page + PAGE_SIZE - Bit_size2, Bit_size2);
        memcpy(&slotCount, page + PAGE_SIZE - Bit_size2 * 2, Bit_size2);
        short deletedCount = 0;
        for (short i = slotCount - 1; i >= 0; i--) {
            short ithOffset;
            memcpy(&ithOffset, page + PAGE_SIZE - Bit_size2 * (i * 2 + 2) - Bit_size2, Bit_size2);
            if (ithOffset == -1) { deletedCount++; }
        }
        freeSpace += size;
        memcpy(page + PAGE_SIZE - Bit_size2, &freeSpace, Bit_size2);
        if (slotNum < slotCount - 1) {
            shiftSlots(offset, slotNum + 1, slotCount - 1, page);
        }
        short deletedOffset = -1;
        short deletedLength = -1;
        memcpy(page + PAGE_SIZE - Bit_size2 * (slotNum * 2 + 4), &deletedLength, Bit_size2);
        memcpy(page + PAGE_SIZE - Bit_size2 * (slotNum * 2 + 4) + Bit_size2, &deletedOffset, Bit_size2);
        status = fileHandle.writePage(pageNum, page);
        if (status == -1) {
            if (page != nullptr) free(page);
            return -1;
        }
        if (page != nullptr) free(page);
        return 0;
    }

    // Must Be changed
    RC RecordBasedFileManager::printRecord(const std::vector<Attribute> &recordDescriptor, const void *data,
                                           std::ostream &out) {
        int nullBit = 0, offset = 0;
        int nullIndicatorSize = ceil(recordDescriptor.size() / 8.0);
        char *nullIndicator = (char *) malloc(nullIndicatorSize); memset(nullIndicator,0,nullIndicatorSize);
        memcpy(nullIndicator, (char *) data + offset, nullIndicatorSize);
        offset += nullIndicatorSize;
        for (int i = 0; i < recordDescriptor.size(); i++) {
            out << recordDescriptor[i].name << ": ";
            nullBit = nullIndicator[i / 8] & (1 << (8 - 1 - i % 8));
            if (nullBit == 0) {
                AttrType type = recordDescriptor[i].type;
                if (type == TypeInt) {
                    int val;
                    memcpy(&val, (char *) data + offset, sizeof(int));
                    out << val;
                    offset += sizeof(int);
                } else if (type == TypeReal) {
                    float val;
                    memcpy(&val, (char *) data + offset, sizeof(float));
                    out << val;
                    offset += sizeof(float);
                } else if (type == TypeVarChar) {
                    int strLen;
                    memcpy(&strLen, (char *) data + offset, sizeof(int));
                    offset += sizeof(int);
                    char *str = (char *) malloc(strLen + 1);
                    memset(str, 0, strLen + 1);
                    str[strLen] = '\0';
                    memcpy(str, (char *) data + offset, strLen);
                    out << str;
                    offset += strLen;
                    if (str != nullptr) free(str);
                }
            } else {
                out << "NULL";
            }
            if (i != recordDescriptor.size() - 1) {
                out << ", ";
            }
        }
        out << std::endl;
        if (nullIndicator != nullptr) free(nullIndicator);
        return 0;
    }
    
    RC RecordBasedFileManager::updateRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor,
                                            const void *data, const RID &rid) {
        Record *new_record_pointer = createRecord(fileHandle,recordDescriptor,data);
        
        int pageNum = rid.pageNum;
        short slotNum = rid.slotNum;
        char *page = (char *) malloc(PAGE_SIZE); memset(page,0,PAGE_SIZE);
        RC status = fileHandle.readPage(pageNum, page);
        short slotCount;
        memcpy(&slotCount, page + PAGE_SIZE - 2 * Bit_size2, Bit_size2);
        short offset, recordLen;
        memcpy(&offset, page + PAGE_SIZE - Bit_size2 * (slotNum * 2 + 2) - Bit_size2, Bit_size2);
        memcpy(&recordLen, page + PAGE_SIZE - Bit_size2 * (slotNum * 2 + 4), Bit_size2);
        //already deleted
        if (offset == -1) {
            if (page != nullptr) free(page);
            delete new_record_pointer;
            return -1;
        }
        char flag;
        memcpy(&flag, page + offset, sizeof(char));
        if (flag == -1) {
            RID finalRid;
            memcpy(&finalRid.pageNum, page + offset + sizeof(char), sizeof(int));
            memcpy(&finalRid.slotNum, page + offset + sizeof(char) + sizeof(int), Bit_size2);
            status = updateRecord(fileHandle, recordDescriptor, data, finalRid);
            if (page != nullptr) free(page);
            delete new_record_pointer;
            return status;
        }
        if (recordLen == new_record_pointer->totalSize) {
            memcpy(page + offset, new_record_pointer->record, recordLen);
        } else if (recordLen > new_record_pointer->totalSize) {
            memcpy(page + offset, new_record_pointer->record, new_record_pointer->totalSize);
            short freeSpace;
            memcpy(&freeSpace, page + PAGE_SIZE - Bit_size2, Bit_size2);
            shiftSlots(offset + new_record_pointer->totalSize, slotNum + 1, slotCount - 1, page);
            freeSpace += recordLen - new_record_pointer->totalSize;
            memcpy(page + PAGE_SIZE - Bit_size2, &freeSpace, Bit_size2);
            memcpy(page + PAGE_SIZE - Bit_size2 * (slotNum * 2 + 4), &new_record_pointer->totalSize, Bit_size2);
        } else {
            short freeSpace;
            memcpy(&freeSpace, page + PAGE_SIZE - Bit_size2, Bit_size2);
            if (freeSpace >= new_record_pointer->totalSize - recordLen) {
                shiftSlots(offset + new_record_pointer->totalSize, slotNum + 1, slotCount - 1, page);
                freeSpace -= new_record_pointer->totalSize - recordLen;
                memcpy(page + PAGE_SIZE - Bit_size2, &freeSpace, Bit_size2);
                memcpy(page + PAGE_SIZE - Bit_size2 * (slotNum * 2 + 4), &new_record_pointer->totalSize, Bit_size2);
                memcpy(page + offset, new_record_pointer->record, new_record_pointer->totalSize);
            } else {
                RID newRid;
                insertRecord(fileHandle, recordDescriptor, data, newRid);
                short tombstoneLen = 7;//flag+pageNum+slotNum
                shiftSlots(offset + tombstoneLen, slotNum + 1, slotCount - 1, page);
                freeSpace += recordLen - tombstoneLen;
                memcpy(page + PAGE_SIZE - Bit_size2, &freeSpace, Bit_size2);
                memcpy(page + PAGE_SIZE - Bit_size2 * (slotNum * 2 + 4), &tombstoneLen, Bit_size2);
                char flag = -1;
                int newPageNum = newRid.pageNum;
                short newSlotNum = newRid.slotNum;
                memcpy(page + offset, &flag, sizeof(char));
                offset += sizeof(char);
                memcpy(page + offset, &newPageNum, sizeof(int));
                offset += sizeof(int);
                memcpy(page + offset, &newSlotNum, Bit_size2);
            }
        }
        fileHandle.writePage(pageNum, page);
        if (page != nullptr) free(page);
        delete new_record_pointer;
        return 0;
    }

    RC RecordBasedFileManager::readRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor, const RID &rid, void *data) {
        int pageNum = rid.pageNum;
        short slotNum = rid.slotNum;
        char *page = (char *) malloc(PAGE_SIZE); memset(page,0,PAGE_SIZE);
        RC status = fileHandle.readPage(pageNum, page);
        short offset, recordLen;
        memcpy(&offset, page + PAGE_SIZE - Bit_size2 * (slotNum * 2 + 2) - Bit_size2, Bit_size2);
        memcpy(&recordLen, page + PAGE_SIZE - Bit_size2 * (slotNum * 2 + 4), Bit_size2);
        if (offset == -1) {
            if (page != nullptr) free(page);
            return -1;
        }

        char flag;
        memcpy(&flag, page + offset, sizeof(char));
        if (flag == -1) {
            RID finalRid;
            memcpy(&finalRid.pageNum, page + offset + sizeof(char), sizeof(int));
            memcpy(&finalRid.slotNum, page + offset + sizeof(char) + sizeof(int), Bit_size2);
            if (page != nullptr) free(page);
            return readRecord(fileHandle, recordDescriptor, finalRid, data);
        }

        short recordStart = offset;
        short attribCount;
        memcpy(&attribCount, page + offset, Bit_size2);
        offset += Bit_size2;

        int nullBit = 0;
        short dataOffset = 0;
        int nullIndicatorSize = ceil(recordDescriptor.size() / 8.0);
        char *nullIndicator = (char *) malloc(nullIndicatorSize); memset(nullIndicator,0,nullIndicatorSize);

        memcpy(nullIndicator, (char *) page + offset, nullIndicatorSize);
        memcpy(data, (char *) page + offset, nullIndicatorSize);
        dataOffset += nullIndicatorSize;
        offset += nullIndicatorSize;

        int nonNull = 0;
        for (int i = 0; i < recordDescriptor.size(); i++) {
            nullBit = nullIndicator[i / 8] & (1 << (8 - 1 - i % 8));
            if (nullBit == 0) { nonNull++; }
        }

        short fieldOffset = offset;
        offset += nonNull * Bit_size2;
        short fieldStart = recordStart + Bit_size2 + nullIndicatorSize;

        for (int i = 0; i < recordDescriptor.size(); i++) {
            nullBit = nullIndicator[i / 8] & (1 << (8 - 1 - i % 8));
            if (nullBit == 0) {
                AttrType type = recordDescriptor[i].type;
                if (type == TypeInt) {
                    memcpy((char *) data + dataOffset, (char *) page + offset, sizeof(int));
                    dataOffset += sizeof(int);
                    offset += sizeof(int);
                } else if (type == TypeReal) {
                    memcpy((char *) data + dataOffset, (char *) page + offset, sizeof(float));
                    dataOffset += sizeof(float);
                    offset += sizeof(float);
                } else if (type == TypeVarChar) {
                    short prevEnd, curEnd;
                    int strLen;
                    if (fieldOffset == fieldStart) {
                        prevEnd = Bit_size2 + nullIndicatorSize + Bit_size2 * nonNull;
                    } else { memcpy(&prevEnd, (char *) page + fieldOffset - Bit_size2, Bit_size2); }
                    memcpy(&curEnd, (char *) page + fieldOffset, Bit_size2);
                    strLen = curEnd - prevEnd;
                    memcpy((char *) data + dataOffset, &strLen, sizeof(int));
                    dataOffset += sizeof(int);
                    memcpy((char *) data + dataOffset, (char *) page + offset, strLen);
                    offset += strLen;
                    dataOffset += strLen;
                }
                fieldOffset += Bit_size2;
            }
        }

        if (page != nullptr) free(page);
        if (nullIndicator != nullptr) free(nullIndicator);
        return 0;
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
    //     rbfm_ScanIterator.cu = 0;
    //     rbfm_ScanIterator.curSlot = -1;
    //     rbfm_ScanIterator.maxPage = fileHandle.numOfPages - 1;
    //     rbfm_ScanIterator.setFileHandle(fileHandle);
    //     if (rbfm_ScanIterator.fileHandle.pointer == nullptr) {
    //         //std::cout << "Scanning: fileHandle is pointing to nullptr.\n";
    //         return -1;
    //     }
    //     rbfm_ScanIterator.setRecordDescriptor(recordDescriptor);
    //     //std::cout << "Scanning: successfully set fileHandle and recordDescriptor.\n";
    //     for (int i = 0; i < recordDescriptor.size(); i++) {
    //         if (recordDescriptor[i].name == conditionAttribute) {
    //             rbfm_ScanIterator.setConditionPos(i);
    //             rbfm_ScanIterator.setConditionAttribute(conditionAttribute);
    //             break;
    //         }
    //     }
    //    // std::cout << "Scanning: successfully set condition attributes and position.\n";
    //     rbfm_ScanIterator.setValue(value);
    //     //std::cout << "Scanning: successfully set value.\n";
    //     rbfm_ScanIterator.setAttributeNames(attributeNames);
    //     rbfm_ScanIterator.setCompOp(compOp);
    //    // std::cout << "Scanning: successfully set all.\n";
    //     return 0;
    //     return -1;
    }

    void RecordBasedFileManager::shiftSlots(short targetOffset, short begin, short end, char *&page){
        bool flag = false;
        short beginOffset, endOffset, endSlotSize;

        for(short i=begin;i<end;i++){
            memcpy(&beginOffset,page+ PAGE_SIZE-Bit_size2*(4+i*2)+Bit_size2,Bit_size2);
            if(beginOffset!=-1){
                flag= true;
                break;
            }
        }
        if(!flag){return;}

        for(short i=end;i>=begin;i--){
            memcpy(&endOffset,page+PAGE_SIZE-Bit_size2*(4+i*2)+Bit_size2,Bit_size2);
            memcpy(&endSlotSize, page + PAGE_SIZE - Bit_size2 * (4 + i * 2), Bit_size2);
            if (endOffset != -1) { break; }
        }
        short shiftLength = endOffset + endSlotSize - beginOffset;
        memmove(page + targetOffset, page + beginOffset, shiftLength);
        short changeOffset = targetOffset - beginOffset;
        for (short i = begin; i < end; i++) {
            short tmp;
            memcpy(&tmp, page + PAGE_SIZE - Bit_size2 * (4 + i * 2) + Bit_size2, Bit_size2);
            if (tmp != -1) {
                tmp += changeOffset;
                memcpy(page + PAGE_SIZE - Bit_size2 * (4 + i * 2) + Bit_size2, &tmp, Bit_size2);
            }
        }
    }
    short RecordBasedFileManager::getSlotTable(char *page,short &slotCount,short &slotSize){
    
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
        memcpy(page + PAGE_SIZE - Bit_size2 * 2, &finalSlotCount, Bit_size2);
        freeSpace -= 2 * Bit_size2;//new directory
        memcpy(page + PAGE_SIZE - Bit_size2, &freeSpace, Bit_size2);
        }
        return slotCount;
    }

    RC RecordBasedFileManager::inserRecordNewPage(FileHandle& fileHandle,const std::vector<Attribute>& recordDescriptor, RID &rid,Record *record_pointer){
        
        short slotSize = record_pointer->totalSize;
        char *newPage = (char *) malloc(PAGE_SIZE); memset(newPage,0,PAGE_SIZE);
        short slotCount=0;

        short targetSlot = getSlotTable(newPage,slotCount,slotSize);
        if(targetSlot!=0){
            if(newPage!=nullptr) free(newPage);
            return -1;
        }else{
            short offset = 0;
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
        char *loadPage = (char *) malloc(PAGE_SIZE); memset(loadPage,0,PAGE_SIZE);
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
                memcpy(&targetOffset, loadPage + PAGE_SIZE - Bit_size2 * (2 * targetSlot + 4) + Bit_size2, Bit_size2);
                if(targetSlot<slotCount-1){
                    shiftSlots(targetOffset+slotSize,targetSlot+1,slotCount-1,loadPage);
                }
                memcpy(loadPage+targetOffset, record_pointer->record,record_pointer->totalSize);
            }else{
                short lastOffset;
                memcpy(&lastOffset, loadPage + PAGE_SIZE - Bit_size2 * (2 * slotCount + 2) + Bit_size2, Bit_size2);
                short lastLength;
                memcpy(&lastLength, loadPage + PAGE_SIZE - Bit_size2 * (2 * slotCount + 2), Bit_size2);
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

