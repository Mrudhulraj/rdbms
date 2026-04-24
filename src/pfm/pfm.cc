#include "src/include/pfm.h"

namespace PeterDB {
    PagedFileManager &PagedFileManager::instance() {
        static PagedFileManager _pf_manager = PagedFileManager();
        return _pf_manager;
    }

    PagedFileManager::PagedFileManager() = default;

    PagedFileManager::~PagedFileManager() = default;

    PagedFileManager::PagedFileManager(const PagedFileManager &) = default;

    PagedFileManager &PagedFileManager::operator=(const PagedFileManager &) = default;
 
    RC PagedFileManager::createFile(const std::string &fileName) {
    
        // Check if File already exists
        FILE *fd = fopen(fileName.c_str(),"rb");
        if(fd){
            fclose(fd);
            return -1; // Fail if file already exists
        }

        fd= fopen(fileName.c_str(),"wb"); // Create empty file
    
        // Error handle if failed to create the file
        if(fd != NULL){
            fclose(fd);
            return 0;
        }else{
            return -1;
        }

    }

    RC PagedFileManager::destroyFile(const std::string &fileName) {
        // Check if File exists
        FILE *fd = fopen(fileName.c_str(),"rb");
        if(!fd){
            return -1; // Cannot destroy a nonexistent file
        }
        fclose(fd); // File exists, so close the read handler
        
        // Destroy the file
        if (remove(fileName.c_str()) == 0) {
            return 0;
        }
        std::cout<< "Failed to destroyfile" <<std::endl;
        return -1;
    }

    RC PagedFileManager::openFile(const std::string &fileName, FileHandle &fileHandle) {

        // Error 1: File not created
        FILE *check_fd = fopen(fileName.c_str(), "rb");
        if (!check_fd) {
            return -1;
        }
        fclose(check_fd);

        //Errors: If FileHandle is already pointing to some other file fail
        if(fileHandle.fd!=nullptr){
            return -1;
        }

        fileHandle.fd=fopen(fileName.c_str(),"rb+"); // Must be rb+ to allow writing!
        if(fileHandle.fd==nullptr){
            return -1; // Failed to open file
        }
        return 0;
    }

    RC PagedFileManager::closeFile(FileHandle &fileHandle) {
        // If it's not pointing to any file, return an error
        if (fileHandle.fd == nullptr) {
            return -1;
        }

        //Flush before closing
        fflush(fileHandle.fd);
        int raw_fd = fileno(fileHandle.fd);
        if(fsync(raw_fd)==-1){
            return -1;
        }

        // Close the file and reset the file pointer
        if (fclose(fileHandle.fd) == 0) {
            fileHandle.fd = nullptr;
            return 0;
        }
       
        return -1;
    }

    FileHandle::FileHandle() {
        readPageCounter = 0;
        writePageCounter = 0;
        appendPageCounter = 0;
    }

    FileHandle::~FileHandle() = default;

    RC FileHandle::readPage(PageNum pageNum, void *data) {
        if (this->fd == nullptr) {
            return -1;
        }

        int seekPage = fseek(this->fd, pageNum * PAGE_SIZE, SEEK_SET);
        if (seekPage != 0) {
            return -1;
        }
        size_t readSize = fread(data, PAGE_SIZE, 1, this->fd);
        if (readSize != 1) {
            return -1;
        }
        this->readPageCounter += 1;
        return 0;
    }

    RC FileHandle::writePage(PageNum pageNum, const void *data) {
        if (this->fd == nullptr) {
            return -1;
        }

        int seekPage = fseek(this->fd, pageNum * PAGE_SIZE, SEEK_SET);
        if (seekPage != 0) {
            return -1;
        }
        size_t writeSize = fwrite(data, PAGE_SIZE, 1, this->fd);
        if (writeSize != 1) {
            return -1;
        }
        this->writePageCounter += 1;
        // flush to push written data to disk
        fflush(this->fd);

        return 0;
    }

    RC FileHandle::appendPage(const void *data) {
        if (this->fd == nullptr) {
            return -1;
        }

        int seekPage = fseek(this->fd,0,SEEK_END);// Seek the end of the file
        if(seekPage!=0){
            return -1;
        }
        size_t writeSize = fwrite(data, PAGE_SIZE,1,this->fd);
        if(writeSize!=1){
            return -1;
        }

        // Flush to ensure data is actually written to disk, which updates file size.
        fflush(this->fd);
        this->appendPageCounter+=1;
        return 0;
    }

    unsigned FileHandle::getNumberOfPages() {
        if (this->fd == nullptr) {
            return 0;
        }
        
        int seekPage = fseek(this->fd,0,SEEK_END);
        if(seekPage!=0){
            return -1;
        }
        return ftell(this->fd)/PAGE_SIZE;
    }

    RC FileHandle::collectCounterValues(unsigned &readPageCount, unsigned &writePageCount, unsigned &appendPageCount) {
        readPageCount = readPageCounter;
        writePageCount = writePageCounter;
        appendPageCount = appendPageCounter;
        return 0;
    }

} // namespace PeterDB