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
#include <iomanip>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <cstdint>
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

    static constexpr bool kDebugRecordFormat = true;

    static void dumpHex(const char *label, const void *buffer, size_t size) {
        std::cout << label << " (" << size << " bytes): ";
        const unsigned char *bytes = static_cast<const unsigned char *>(buffer);
        for (size_t i = 0; i < size; i++) {
            std::cout << std::hex << std::setw(2) << std::setfill('0')
                      << static_cast<int>(bytes[i]) << " ";
        }
        std::cout << std::dec << "\n";
    }

    static void dumpInsertedRecord(const Record &record, const std::vector<Attribute> &recordDescriptor) {
        if (!kDebugRecordFormat || record.record == nullptr) {
            return;
        }
        short attribCount = 0;
        memcpy(&attribCount, record.record, Bit_size2);
        int nullIndicatorSize = static_cast<int>(ceil(recordDescriptor.size() / 8.0));
        const char *nullIndicator = record.record + Bit_size2;
        const char *offsetsStart = record.record + Bit_size2 + nullIndicatorSize;
        int headerSize = Bit_size2 + nullIndicatorSize + static_cast<int>(recordDescriptor.size()) * Bit_size2;

        std::cout << "[RBFM] Inserted record format\n";
        std::cout << "  attribCount: " << attribCount << "\n";
        dumpHex("  nullIndicator", nullIndicator, nullIndicatorSize);
        for (size_t i = 0; i < recordDescriptor.size(); i++) {
            short endOffset = 0;
            memcpy(&endOffset, offsetsStart + i * Bit_size2, Bit_size2);
            std::cout << "  offset[" << i << "]: " << endOffset << "\n";
        }
        int dataBytes = record.recordSize - headerSize;
        if (dataBytes > 0) {
            dumpHex("  data", record.record + headerSize, dataBytes);
        } else {
            std::cout << "  data: <empty>\n";
        }
    }

    static void dumpReadRecord(const std::vector<Attribute> &recordDescriptor, const void *data) {
        if (!kDebugRecordFormat || data == nullptr) {
            return;
        }
        int nullIndicatorSize = static_cast<int>(ceil(recordDescriptor.size() / 8.0));
        const char *bytes = static_cast<const char *>(data);
        std::cout << "[RBFM] Read record output format\n";
        dumpHex("  nullIndicator", bytes, nullIndicatorSize);
        int offset = nullIndicatorSize;
        for (size_t i = 0; i < recordDescriptor.size(); i++) {
            int nullBit = bytes[i / 8] & (1 << (8 - 1 - i % 8));
            std::cout << "  field[" << i << "] " << recordDescriptor[i].name << ": ";
            if (nullBit) {
                std::cout << "NULL\n";
                continue;
            }
            if (recordDescriptor[i].type == TypeInt) {
                int val = 0;
                memcpy(&val, bytes + offset, sizeof(int));
                offset += sizeof(int);
                std::cout << val << "\n";
            } else if (recordDescriptor[i].type == TypeReal) {
                float val = 0.0f;
                memcpy(&val, bytes + offset, sizeof(float));
                offset += sizeof(float);
                std::cout << val << "\n";
            } else {
                int len = 0;
                memcpy(&len, bytes + offset, sizeof(int));
                offset += sizeof(int);
                std::string s(bytes + offset, len);
                offset += len;
                std::cout << "\"" << s << "\"" << " (len=" << len << ")\n";
            }
        }
    }

    static bool isFieldNull(Record *p,int i){
        auto *indicator=  p->nullIndicatorArray;
        return (p->nullIndicatorArray[i/8] & (1 << (7 - (i%8)))) != 0;
    }

    static int calculateRecordSize(Record &p,const std::vector<Attribute> &recordDescriptor,const void *data){
        const char *in = (const char*) data;
        int readOffset = p.nullIndicatorSize; // position in client input to read next field
        int dataBytes = 0; // bytes that will actually be stored in data region (do NOT include 4-byte varchar length)
        for(size_t r = 0; r < p.attribCount; ++r){
            if(!isFieldNull(&p, (int)r)){
                AttrType t = recordDescriptor[r].type;
                if(t == TypeInt || t == TypeReal){
                    dataBytes += 4;
                    readOffset += 4;
                } else { // VarChar: client input is [int len][bytes], on-disk we store only bytes
                    int varCharLen = 0;
                    memcpy(&varCharLen, in + readOffset, 4);
                    readOffset += 4 + varCharLen;
                    dataBytes += varCharLen;
                }
            }
        }
        return dataBytes;
    }

    static int getSlotCount(const char *pageData) {
        int slotCount = 0;
        memcpy(&slotCount, pageData + PAGE_SIZE - Bit_size2, Bit_size2);
        return slotCount;
    }

    static int getFreeSpaceValue(const char *pageData) {
        int freeSpace = 0;
        memcpy(&freeSpace, pageData + PAGE_SIZE - 2 * Bit_size2, Bit_size2);
        return freeSpace;
    }

    static uint16_t createSlot(char *pageData, uint16_t slotCount, uint16_t freeSpaceOffset, uint16_t recordSize) {
        uint16_t newSlotNum = slotCount;
        uint16_t newSlotOffset = freeSpaceOffset;
        memcpy(pageData + PAGE_SIZE - Bit_size2 * (slotCount * 2 + 4), &recordSize, Bit_size2);
        memcpy(pageData + PAGE_SIZE - Bit_size2 * (slotCount * 2 + 4) + Bit_size2, &newSlotOffset, Bit_size2);
        slotCount++;
        memcpy(pageData + PAGE_SIZE - Bit_size2, &slotCount, Bit_size2);
        return newSlotNum;
    }

    PeterDB::Record* createRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor,const void *data){
        // Creates a Record with the following
        //typedef struct Record{
        //     short attribCount;
        //     int dataoffset;
        //     char nullIndicatorArray[];
        //     Record(int i): attribCount(i), nullIndicatorArray(ceil(attribCount/8.0)){}
        // }Record;
        // See HOW TO LOAD THE VALUES
        

        // Creates record with the nullIndicator size initialized
        // recordSize set to 0 need to track this value
        Record  *p = new Record(recordDescriptor.size());
        // Copy first set of bytes for storing the nullIndicatorArray
        memcpy(p->nullIndicatorArray,data,p->nullIndicatorSize);

        //Calculate the null Attributes and the size of the record
        // Record size = #Attrib + NullIndicator Size + #Fields*2 + Actual Record Size
        // recordSize still doesnt hold the data
        // endOffset: Tells the end of actual data offset in the reciord
        int headerSize = Bit_size2 + p->nullIndicatorSize + p->attribCount*Bit_size2;
        int dataBytes= calculateRecordSize(*p,recordDescriptor,data);
        p->recordSize= headerSize + dataBytes;

        int endOffset = headerSize;
        // Curroffset indicates attriboffset record beginning
        int currOffset =  Bit_size2 + p->nullIndicatorSize;
        int dataOffset = p->nullIndicatorSize;

        // Create the record
        p->record = (char *)calloc(1, p->recordSize);
        memcpy(p->record,&p->attribCount, Bit_size2);
        memcpy(p->record+Bit_size2,p->nullIndicatorArray, p->nullIndicatorSize);

        // calculate Offsets of each field
        for(size_t r =0 ; r < p->attribCount; r++){
            // Not null we need to increase the offset
            if(!isFieldNull(p,(int)r)){
                if(recordDescriptor[r].type == PeterDB::TypeInt || recordDescriptor[r].type == PeterDB::TypeReal){
                    unsigned short off = static_cast<unsigned short>(endOffset + 4);
                    memcpy(p->record+currOffset,  &off, Bit_size2);
                    endOffset += 4;
                    currOffset += Bit_size2;
                    dataOffset += 4;
                }else{
                    // Calculate the varchar length from the data
                    int varCharLen;
                    memcpy(&varCharLen, (const char *) data + dataOffset, 4);
                    dataOffset += 4 + varCharLen;

                    // We got the varcharlen
                    // Get the offset for the field and copy it to the record
                    unsigned short off = static_cast<unsigned short>(endOffset + varCharLen);
                    memcpy(p->record+currOffset,  &off, Bit_size2);
                    endOffset += varCharLen;
                    currOffset += Bit_size2;
                }
            }else{
                unsigned short off = static_cast<unsigned short>(endOffset);
                memcpy(p->record+currOffset,  &off, Bit_size2); 
                currOffset += Bit_size2;
            }
        }

        // finally copy the record to the tail end of the p->record
        char *dest = p->record + headerSize;
        int inOffset = p->nullIndicatorSize;
        const char *in = (const char*) data;
        for(size_t r = 0; r < p->attribCount; ++r){
            if(!isFieldNull(p, (int)r)){
                AttrType t = recordDescriptor[r].type;
                if(t == TypeInt || t == TypeReal){
                    memcpy(dest, in + inOffset, 4);
                    dest += 4;
                    inOffset += 4;
                } else { // VarChar: read length from client input, copy only bytes
                    int varCharLen = 0;
                    memcpy(&varCharLen, in + inOffset, 4);
                    inOffset += 4;
                    if(varCharLen > 0){
                        memcpy(dest, in + inOffset, varCharLen);
                        dest += varCharLen;
                        inOffset += varCharLen;
                    }
                }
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
        Record *rp = createRecord(fileHandle,recordDescriptor,data);
        dumpInsertedRecord(*rp, recordDescriptor);

        int neededSpace = std::max(6,rp->recordSize);
        unsigned numPages= fileHandle.getNumberOfPages();
        char tmpPage[PAGE_SIZE];
        uint16_t freeSpaceOffset = 0, pageSlotCount = 0;
        int finalPage = -1;

        if(numPages>0){
            fileHandle.readPage(numPages-1, tmpPage);
            pageSlotCount = getSlotCount(tmpPage);
            freeSpaceOffset = getFreeSpaceValue(tmpPage);

            int availableSpace = PAGE_SIZE - (int)freeSpaceOffset - ((int)pageSlotCount * SLOT_SIZE) - 2*Bit_size2;
            if(availableSpace>=neededSpace+SLOT_SIZE){
                finalPage = numPages -1;
            }
        }

        if(finalPage ==-1){
            int pageIter = 0;
            if(numPages>0) pageIter = numPages - 1;

            for(int i = 0; i<pageIter;i++){
                fileHandle.readPage(i, tmpPage);
                pageSlotCount = getSlotCount(tmpPage);
                freeSpaceOffset = getFreeSpaceValue(tmpPage);

                int availableSpace = PAGE_SIZE - (int)freeSpaceOffset - ((int)pageSlotCount * SLOT_SIZE) - 2*Bit_size2;
                if(availableSpace>=neededSpace+SLOT_SIZE){
                    finalPage = i;
                    break;
                }
            }
        }

        if(finalPage == -1){
            memset(tmpPage,0,PAGE_SIZE);
            pageSlotCount =0;
            freeSpaceOffset=0;
            finalPage = numPages;
            // initialize footer for new page
            memcpy(tmpPage + PAGE_SIZE - (2 * Bit_size2), &freeSpaceOffset, Bit_size2);
            memcpy(tmpPage + PAGE_SIZE - Bit_size2, &pageSlotCount, Bit_size2);
        }

        // record starts here
        uint16_t recordOffset = freeSpaceOffset;

        // write record
        memcpy(tmpPage + recordOffset, rp->record, rp->recordSize);

        // advance free space
        freeSpaceOffset += rp->recordSize;
        memcpy(tmpPage + PAGE_SIZE - (2 * Bit_size2), &freeSpaceOffset, Bit_size2);

        // create slot with recordOffset (NOT end offset)
        uint16_t usedSlot = createSlot(tmpPage, pageSlotCount, recordOffset, rp->recordSize);

        fileHandle.writePage(finalPage, tmpPage);

        rid.pageNum= finalPage;
        rid.slotNum= usedSlot;
        return 0;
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
                    if (name == attributeName) {
                        memcpy((char *) data, (char *) record + offset, sizeof(int));
                        break;
                    }
                    offset += sizeof(int);
                } else if (type == TypeReal) {
                    int readReal;
                    memcpy(&readReal, (char *) record + offset, sizeof(float));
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

        // Create the tmpPage
        char *tmpPage = (char *) calloc(1,PAGE_SIZE);
        int pageNum = rid.pageNum;
        short slotNum = rid.slotNum;
        RC status = fileHandle.readPage(pageNum, tmpPage);
        
        //recordOffset and recordsize
        //Read it based on the record slotNum
        short recordOffset, recordSize;
        int slotLocation = PAGE_SIZE - (SLOT_SIZE * (slotNum + 1) + 4);
        memcpy(&recordSize, tmpPage + slotLocation, Bit_size2);
        memcpy(&recordOffset, tmpPage + slotLocation + Bit_size2, Bit_size2);

        if (recordOffset == -1) {
            if (tmpPage != nullptr) free(tmpPage);
            return -1;
        }

        // Read the slotCount and the freeSpace in the page
        short freeSpace, slotCount;
        memcpy(&freeSpace, tmpPage + PAGE_SIZE - Bit_size2, Bit_size2);
        memcpy(&slotCount, tmpPage + PAGE_SIZE - Bit_size2 * 2, Bit_size2);

        // Delete the record        
        if (slotNum < slotCount - 1) {
            shiftSlots(recordOffset, slotNum + 1, slotCount - 1, tmpPage);
        }

        // Mark the record deleted
        short deletedOffset = -1;
        short deletedLength = -1;
        memcpy(tmpPage + slotLocation, &deletedLength, Bit_size2);
        memcpy(tmpPage + slotLocation + Bit_size2, &deletedOffset, Bit_size2);
        
        // Update free space after deleting the record
        freeSpace += recordSize;
        memcpy(tmpPage + PAGE_SIZE - Bit_size2, &freeSpace, Bit_size2);

        //Push page to disk
        status = fileHandle.writePage(pageNum, tmpPage);
        if (status == -1) {
            if (tmpPage != nullptr) free(tmpPage);
            return -1;
        }
        if (tmpPage != nullptr) free(tmpPage);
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
        if (recordLen == new_record_pointer->recordSize) {
            memcpy(page + offset, new_record_pointer->record, recordLen);
        } else if (recordLen > new_record_pointer->recordSize) {
            memcpy(page + offset, new_record_pointer->record, new_record_pointer->recordSize);
            short freeSpace;
            memcpy(&freeSpace, page + PAGE_SIZE - Bit_size2, Bit_size2);
            shiftSlots(offset + new_record_pointer->recordSize, slotNum + 1, slotCount - 1, page);
            freeSpace += recordLen - new_record_pointer->recordSize;
            memcpy(page + PAGE_SIZE - Bit_size2, &freeSpace, Bit_size2);
            memcpy(page + PAGE_SIZE - Bit_size2 * (slotNum * 2 + 4), &new_record_pointer->recordSize, Bit_size2);
        } else {
            short freeSpace;
            memcpy(&freeSpace, page + PAGE_SIZE - Bit_size2, Bit_size2);
            if (freeSpace >= new_record_pointer->recordSize - recordLen) {
                shiftSlots(offset + new_record_pointer->recordSize, slotNum + 1, slotCount - 1, page);
                freeSpace -= new_record_pointer->recordSize - recordLen;
                memcpy(page + PAGE_SIZE - Bit_size2, &freeSpace, Bit_size2);
                memcpy(page + PAGE_SIZE - Bit_size2 * (slotNum * 2 + 4), &new_record_pointer->recordSize, Bit_size2);
                memcpy(page + offset, new_record_pointer->record, new_record_pointer->recordSize);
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

        char *tmpPage = (char *) calloc(1, PAGE_SIZE);
        RC status = fileHandle.readPage(pageNum, tmpPage);
        if (status == -1) { if (tmpPage) free(tmpPage); return -1; }

        short slotCount = getSlotCount(tmpPage);
        if (slotNum < 0 || slotNum >= slotCount) {
            if (tmpPage) free(tmpPage);
            return -1;
        }

        short recordOffset, recordLen;
        int slotLocation = PAGE_SIZE - (SLOT_SIZE * (slotNum + 1) + 4);
        memcpy(&recordLen, tmpPage + slotLocation, Bit_size2);
        memcpy(&recordOffset, tmpPage + slotLocation + Bit_size2, Bit_size2);

        if (recordOffset == -1) { if (tmpPage) free(tmpPage); return -1; }

        // If the record is moved else where recursively call until we reach the right page
        // Flag indicates the record is valid or not
        // Followed by pageNum and the slotNum
        // total 6 bytes
        char flag;
        memcpy(&flag, tmpPage + recordOffset, sizeof(char));
        if (flag == -1) {
            RID finalRid;
            memcpy(&finalRid.pageNum, tmpPage + recordOffset + sizeof(char), sizeof(int));
            memcpy(&finalRid.slotNum, tmpPage + recordOffset + sizeof(char) + sizeof(int), Bit_size2);
            if (tmpPage != nullptr) free(tmpPage);
            return readRecord(fileHandle, recordDescriptor, finalRid, data);
        }

         // Normal record: parse according to createRecord layout
        short recordStart = recordOffset;
        short attribCount;
        memcpy(&attribCount, tmpPage + recordStart, Bit_size2);

        int nullIndicatorSize = static_cast<int>(ceil(recordDescriptor.size() / 8.0));
        // copy nullIndicator to output buffer first
        memcpy(data, tmpPage + recordStart + Bit_size2, nullIndicatorSize);

        // compute header sizes and set pointers
        short headerSize = Bit_size2 + nullIndicatorSize + (short)(recordDescriptor.size() * Bit_size2);
        short offsetsStart = recordStart + Bit_size2 + nullIndicatorSize; // where stored offsets begin
        short dataStart = recordStart + headerSize;                         // where actual field bytes begin

        // pointer to walk offsets and data
        short fieldOffsetPtr = offsetsStart;
        short dataPtr = dataStart;
        int dataOffset = nullIndicatorSize; // position inside output buffer past nullIndicator

        // iterate fields in order
        for (size_t i = 0; i < recordDescriptor.size(); i++) {
            int nullBit = ( (tmpPage[recordStart + Bit_size2 + (i/8)] >> (7 - (i%8))) & 0x1 ) ? 1 : 0;
            if (nullBit) {
                // NULL: output should have nothing beyond null-indicator; tests expect a special handling in RM layer
                continue;
            }

            AttrType type = recordDescriptor[i].type;
            if (type == TypeInt || type == TypeReal) {
                // copy 4 bytes
                memcpy((char*)data + dataOffset, tmpPage + dataPtr, 4);
                dataPtr += 4;
                dataOffset += 4;
                // advance fieldOffsetPtr by 2 bytes (offset entry)
                fieldOffsetPtr += Bit_size2;
            } else { // VarChar
                // read current end offset (absolute relative to recordStart)
                short curEnd;
                memcpy(&curEnd, tmpPage + fieldOffsetPtr, Bit_size2);

                // compute previous end
                short prevEnd;
                if (fieldOffsetPtr == offsetsStart) {
                    prevEnd = headerSize;
                } else {
                    memcpy(&prevEnd, tmpPage + fieldOffsetPtr - Bit_size2, Bit_size2);
                }

                int strLen = curEnd - prevEnd;
                // write length (4 bytes) then bytes
                memcpy((char*)data + dataOffset, &strLen, sizeof(int));
                dataOffset += sizeof(int);
                memcpy((char*)data + dataOffset, tmpPage + recordStart + prevEnd, strLen);
                dataOffset += strLen;

                // advance data pointer by strLen and offsets pointer by 2
                dataPtr += strLen;
                fieldOffsetPtr += Bit_size2;
            }
        }

        if (tmpPage) free(tmpPage);
        dumpReadRecord(recordDescriptor, data);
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

        for(short i=begin;i<=end;i++){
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
        for (short i = begin; i <= end; i++) {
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
} // namespace PeterDB

