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
        return pfm.openFile(fileName.c_str(),*fileHandle);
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
        int nullFieldsIndicatorActualSize = (int)ceil((double)recordDescriptor.size() / CHAR_BIT);
        unsigned char *nullsIndicator = (unsigned char *)data;
        
        int data_size = nullFieldsIndicatorActualSize;
        char *currData = (char *)data + nullFieldsIndicatorActualSize;

        int attr_index = 0;
        for(auto itr = recordDescriptor.begin(); itr != recordDescriptor.end(); itr++){
            Attribute attr = *itr;
            int byte_index = attr_index / CHAR_BIT;
            int bit_index = attr_index % CHAR_BIT;
            bool isNull = (nullsIndicator[byte_index] & (1 << (7 - bit_index))) != 0;
            attr_index++;
            
            if (isNull) {
                continue;
            }
            
            switch (attr.type)
            {
            case TypeInt:
            case TypeReal:
                data_size += 4;
                currData += 4;
                break;
            case TypeVarChar:
                int varCharLen = *(int *)currData;
                currData += 4 + varCharLen;
                data_size += 4 + varCharLen;
                break;
            }
        }
        int total_data_size= PAGE_SIZE - SLOT_PER_PAGE * 8;
        if(data_size + sizeof(RID)>total_data_size){
            return -1;
        }
        int pageNumber = fileHandle.getNumberOfPages();
        bool isPutIn = false;
        for(int i = 0; i < pageNumber; i++)
	    {  
		isPutIn = false;
		void* aPage = malloc(PAGE_SIZE);
		fileHandle.readPage(i, aPage);
		char* calPage = (char*)aPage;
		char* charSlotDirectory = calPage + PAGE_SIZE - sizeof(SlotHeader) - sizeof(SlotDirectory);
		SlotDirectory* slotDirectory = (SlotDirectory*)charSlotDirectory;
		char* charSlotHeader = calPage + PAGE_SIZE - sizeof(SlotHeader);
		SlotHeader* slotHeader = (SlotHeader*)charSlotHeader;
		for(int slotNum = 1; slotNum < SLOT_PER_PAGE; slotNum++)
		{
			if(slotDirectory->offset == 0)
			{
				if(slotDirectory->length == 0)
				{
					// Empty slot
					if(slotNum == 1 && slotDirectory->length == 0)
					{
						// The first slot
						writeRecordToPage(calPage, i, data, data_size, 0, slotDirectory, slotHeader,
								rid, slotNum, data_size+sizeof(RID));
						isPutIn = true;
						break;
					}
					if(slotNum != 1)
					{
						int offsetNow = slotHeader->freeSpacePointer;
						// Calculate whether space is enough
						if(total_data_size - offsetNow - sizeof(RID) >= data_size)
						{
							// Space is enough to put in data
							writeRecordToPage(calPage, i, data, data_size, offsetNow, slotDirectory,
									slotHeader, rid, slotNum, offsetNow+data_size+sizeof(RID));
							isPutIn = true;
							break;
						} else
						{
							// Space is not enough, next page
							break;
						}
					}
				} else if(slotDirectory->length != 0 && slotNum != 1)
				{
					if(slotDirectory->length >= data_size + sizeof(RID))
					{
						// In this case the slot once had some data but was removed out
						int offsetNow;
						SlotDirectory* lastSlot = slotDirectory + 1;
						offsetNow = lastSlot->offset + lastSlot->length;
						writeRecordToPage(calPage, i, data, data_size, offsetNow, slotDirectory,
								slotHeader, rid, slotNum, offsetNow+data_size+sizeof(RID));
						isPutIn = true;
						break;
					} else
					{
						break;
					}
				}
				{

				}
			}
			// Change slot
			slotDirectory--;
		}
		if(isPutIn)
		{
			// Write back to disk
			fileHandle.writePage(i, aPage);
			free(aPage);
			break;
		}
		free(aPage);
	}
	if(!isPutIn)
	{
		// No space in existed pages, create new page
		void* newPage = malloc(PAGE_SIZE);
		fileHandle.appendPage(newPage);
		free(newPage);
		initializePage(fileHandle, pageNumber);
		void* aPage = malloc(PAGE_SIZE);
		fileHandle.readPage(pageNumber, aPage);
		char* calPage = (char*)aPage;
		char* charSlotDirectory = calPage + PAGE_SIZE - sizeof(SlotHeader) - sizeof(SlotDirectory);
		SlotDirectory* slotDirectory = (SlotDirectory*)charSlotDirectory;
		char* charSlotHeader = calPage + PAGE_SIZE - sizeof(SlotHeader);
		SlotHeader* slotHeader = (SlotHeader*)charSlotHeader;
		writeRecordToPage(calPage, pageNumber, data, data_size, 0,
				slotDirectory, slotHeader, rid, 1, data_size+sizeof(RID));
		fileHandle.writePage(pageNumber, aPage);
		free(aPage);
	}
    return 0;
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
        int nullFieldsIndicatorActualSize = (int)ceil((double)recordDescriptor.size() / CHAR_BIT);
        unsigned char *nullsIndicator = (unsigned char *)data;

        int offset = nullFieldsIndicatorActualSize;

        for(unsigned int i=0; i<recordDescriptor.size(); i++)
        {
            int byte_index = i / CHAR_BIT;
            int bit_index = i % CHAR_BIT;
            bool isNull = (nullsIndicator[byte_index] & (1 << (7 - bit_index))) != 0;

            if (isNull) {
                continue;
            }

            if (recordDescriptor[i].type == TypeVarChar)
            {
                int varCharLength;
                memcpy(&varCharLength, (char *)data + offset, sizeof(int));
                offset += 4 + varCharLength;
            }
            else {
                offset += 4;
            }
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
RC RecordBasedFileManager::initializePage(FileHandle &fileHandle, int pageNum)
{
	void* aPage = malloc(PAGE_SIZE);
	char* pointer = (char*)aPage;
	pointer += (PAGE_SIZE - SLOT_PER_PAGE*8);
	std::vector<SlotDirectory> slots;
	for(int i = 0; i < SLOT_PER_PAGE - 1; i++)
	{
		SlotDirectory slot;
		slots.push_back(slot);
	}
	memcpy(pointer, &slots, SLOT_PER_PAGE*8);
	SlotHeader header;
	header.slotTotal = SLOT_PER_PAGE;
	pointer += (SLOT_PER_PAGE - 1)*8;
	memcpy(pointer, &header, 8);
	fileHandle.writePage(pageNum, aPage);
	free(aPage);
	return 0;
}

RC RecordBasedFileManager::writeRecordToPage(char* aPage, int pageNum, const void* data, int dataSize, int offset,
		SlotDirectory* slotDirectory, SlotHeader* slotHeader, RID &rid, int slotNum, int pointOffset)
{
	rid.pageNum = pageNum;
	rid.slotNum = slotNum;
	memcpy(aPage+offset, &rid, sizeof(RID));
	memcpy(aPage+offset+sizeof(RID), data, dataSize);
	slotDirectory->offset = offset;
	slotDirectory->length = dataSize + sizeof(RID);
	slotHeader->freeSpacePointer = pointOffset;
	return 0;
}


} // namespace PeterDB

