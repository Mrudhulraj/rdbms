#include "src/include/rbfm.h"
#include<vector>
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

    RC RecordBasedFileManager::createFile(const std::string &fileName) {
        if(pfm.createFile(fileName.c_str())!=0){
            return -1;
        }        
        FileHandle *fileHandle;
        pfm.openFile(fileName.c_str(),*fileHandle);
    }

    RC RecordBasedFileManager::destroyFile(const std::string &fileName) {
        return pfm.destroyFile(fileName.c_str());
    }

    RC RecordBasedFileManager::openFile(const std::string &fileName, FileHandle &fileHandle) {
        return pfm.openFile(fileName.c_str(), fileHandle);
    }

    RC RecordBasedFileManager::closeFile(FileHandle &fileHandle) {
        return pfm.closeFile(fileHandle);
    }

    RC RecordBasedFileManager::insertRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor,
                                            const void *data, RID &rid) {
        int data_size=0;
        char *currData = (char *) data;

        for(std::vector<Attribute>::const_iterator itr= recordDescriptor.begin(); itr != recordDescriptor.end();itr++){
            Attribute attr = *itr;
            switch (attr.type)
            {
            case TypeInt:
            case TypeReal:
                data_size+=4;
                currData+=4;
                break;
            default:
                int *varCharLen=(int *)currData;
                currData +=4;
                data_size+=4;
                currData += *varCharLen;
                data_size += *varCharLen;
                break;
            }
        int total_data_size= PAGE_SIZE - SLOT_PER_PAGE * 8;
        if(data_size + sizeof(RID)>total_data_size){
            return -1;
        }
        int pageNumnber = fileHandle.getNumberOfPages();
        bool isPutIn;
        
        }
    }

    RC RecordBasedFileManager::resolveRID(char *firstSlot, char *occupiedSlots, const void *data, const RID &rid)
    {
        int offset = PAGE_SIZE - 2*(PAGE_SIZE / SLOT_SIZE) + 2*rid.slotNum;

        memcpy(firstSlot, (char *)data+offset, sizeof(char));
        memcpy(occupiedSlots, (char *)data+offset+1, sizeof(char));

        return 0;
    }

    int RecordBasedFileManager::getRecordLen(const std::vector<Attribute> &recordDescriptor, const void *data)
    {
        int offset = 0;
        for(unsigned int i=0; i<recordDescriptor.size(); i++)
        {
            if (recordDescriptor[i].type == TypeVarChar)
            {
                int varCharLength;
                memcpy(&varCharLength, (char *)data + offset, sizeof(int));
                offset += varCharLength;
            }
            offset += 4;
        }

        return offset;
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

    // RC RecordBasedFileManager::deleteRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor,
    //                                         const RID &rid) {
    //     return -1;
    // }

    RC RecordBasedFileManager::printRecord(const std::vector<Attribute> &recordDescriptor, const void *data,
                                           std::ostream &out) {
      int offset = 0;

    int nullFieldsIndicatorActualSize = (int) ceil((double) recordDescriptor.size() / 1 );
    unsigned char nullsIndicator[nullFieldsIndicatorActualSize];
    memcpy(nullsIndicator, data, (size_t) nullFieldsIndicatorActualSize);
    offset += nullFieldsIndicatorActualSize;

    for (Attribute i : recordDescriptor) {
        std::cout << i.name << " : ";

        switch (i.type) {
            case TypeInt: {
                int intVal = 0;
                memcpy(&intVal, (char *) data + offset,Bit_size_int);
                offset +=Bit_size_int;
                std::cout << intVal << "\t";
                break;
            }
            case TypeReal: {
                float val = 0;
                memcpy(&val, (char *) data + offset, Bit_size_float);
                offset += Bit_size_float;
                std::cout << val << "\t";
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
                std::cout << val << "\t";
                break;
            }
        }
    }
    std::cout << std::endl;
    return 0;
    }
    
    RC RecordBasedFileManager::updateRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor,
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

} // namespace PeterDB

