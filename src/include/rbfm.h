#ifndef _rbfm_h_
#define _rbfm_h_

#include <vector>
#include <string>
#include <cstring>
#include <cstdint>
#include <limits>
#include "pfm.h"

namespace PeterDB {

    typedef struct {
        unsigned pageNum;
        unsigned short slotNum;
    } RID;


    typedef enum {
        TypeInt = 0, TypeReal, TypeVarChar
    } AttrType;

    typedef unsigned AttrLength;

    typedef struct Attribute {
        std::string name;
        AttrType type;
        AttrLength length;
    } Attribute;

    typedef enum {
        EQ_OP = 0,
        LT_OP,
        LE_OP,
        GT_OP,
        GE_OP,
        NE_OP,
        NO_OP
    } CompOp;

    #define FIELD_NUM_SIZE sizeof(short)
    #define INDEX_SIZE 2
    class Record {
    public:
        Record(const std::vector<Attribute> &recordDescriptor,
               const void *data, RID &rid);
        ~Record();
        bool isNull(int);
        const char* getRecord() const;
        void getData(std::vector<Attribute> &recordDescriptor, char* data);
        unsigned getSize(){
            return size - FIELD_NUM_SIZE-INDEX_SIZE*this->fieldNum;
        }
        RID rid;
        short int  fieldNum;
        short int  size;
        short int* index;
        void buildRecord(const std::vector<Attribute> &descriptor, const void* data);
        char* flag;
        char* data;

        void getAttribute(std::string attrName, std::vector<Attribute> attrs, char *data);
    };

    /********************************************************************
    * The scan iterator is NOT required to be implemented for Project 1 *
    ********************************************************************/

# define RBFM_EOF (-1)


    const uint16_t TOMBSTONE_MARKER = 0xFFFE;

    const uint16_t DELETED_MARKER = 0xFFFF;



    class RBFM_ScanIterator {
    public:
        RBFM_ScanIterator() = default;;

        ~RBFM_ScanIterator() = default;;

        RC getNextRecord(RID &rid, void *data);

        RC close();

        FileHandle *fileHandle = nullptr;
        std::vector<Attribute> recordDescriptor;
        std::string conditionAttribute;
        CompOp compOp;
        std::vector<unsigned char> value;
        bool hasValue = false;
        std::vector<std::string> attributeNames;

        unsigned currentPageNum = 0;
        unsigned short currentSlotNum = 0;
        bool isOpen = false;
    };

    class RecordBasedFileManager {
    public:
        static RecordBasedFileManager &instance();                          // Access to the singleton instance

        RC createFile(const std::string &fileName);                         // Create a new record-based file

        RC destroyFile(const std::string &fileName);                        // Destroy a record-based file

        RC openFile(const std::string &fileName, FileHandle &fileHandle);   // Open a record-based file

        RC closeFile(FileHandle &fileHandle);                               // Close a record-based file



        RC insertRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor, const void *data,
                        RID &rid);


        RC readRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor, const RID &rid, void *data);

        RC readRawRecord(FileHandle &fileHandle, const RID &rid, void *data);

        RC printRecord(const std::vector<Attribute> &recordDescriptor, const void *data, std::ostream &out);

        /*****************************************************************************************************
        * IMPORTANT, PLEASE READ: All methods below this comment (other than the constructor and destructor) *
        * are NOT required to be implemented for Project 1                                                   *
        *****************************************************************************************************/

        RC deleteRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor, const RID &rid);


        RC updateRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor, const void *data,
                        const RID &rid);

        RC readAttribute(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor, const RID &rid,
                         const std::string &attributeName, void *data);

        int getAttrPos(const std::vector<Attribute> &recordDescriptor, char* recordData, short id);

        RC scan(FileHandle &fileHandle,
                const std::vector<Attribute> &recordDescriptor,
                const std::string &conditionAttribute,
                const CompOp compOp,                  // comparison type such as "<" and "="
                const void *value,                    // used in the comparison
                const std::vector<std::string> &attributeNames, // a list of projected attributes
                RBFM_ScanIterator &rbfm_ScanIterator);


        static int getRecordSize(const std::vector<Attribute> &recordDescriptor, const void *data);

    protected:
        RecordBasedFileManager();                                                   // Prevent construction
        ~RecordBasedFileManager();                                                  // Prevent unwanted destruction
        RecordBasedFileManager(const RecordBasedFileManager &);                     // Prevent construction by copying
        RecordBasedFileManager &operator=(const RecordBasedFileManager &);          // Prevent assignment
    
    };

    // #define SLOT_SIZE_NEW sizeof(std::pair<unsigned, unsigned>)
    #define FLOAT_DIFF 0.0000001
    enum pageInfo {
        INFO_OFFSET = 0,
        DATA_OFFSET,
        SLOT_NUM,
        PAGE_INFO_NUM
    };
} // namespace PeterDB

#endif // _rbfm_h_
