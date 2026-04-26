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

    void PagedFileManager::printStats(const std::string Input, FileHandle &fileHandle){
        std::cout<< Input<<fileHandle.getNumberOfPages() << std::endl;
    }

    RC PagedFileManager::createFile(const std::string &fileName) {
        // Check if file exists
        struct stat buffer;
        if(stat(fileName.c_str(),&buffer)==0){
            return -1;
        }
        
        // Create a file with content cleared completely aka overwritten mode
        FILE *fd= fopen(fileName.c_str(),"wb+");

        // Error handle if failed to create the file
        if(fd != NULL){
            // Set the initial values of the file attributes readPages,writePages and appendPages 
            unsigned int readPagesCnt=0;
            unsigned int writePagesCnt=0;
            unsigned int appendPagesCnt=0;
            fseek(fd,0,SEEK_SET);
            fwrite(&readPagesCnt,sizeof(unsigned int),1,fd);
            fwrite(&writePagesCnt,sizeof(unsigned int),1,fd);
            fwrite(&appendPagesCnt,sizeof(unsigned int),1,fd);
            unsigned end = 0;
            fseek(fd, PAGE_SIZE - sizeof(unsigned), SEEK_SET);
            fwrite(&end, sizeof(unsigned), 1, fd);
            fclose(fd);
            return 0;
        }

        return -1; // Failed to create a file

    }

    RC PagedFileManager::destroyFile(const std::string &fileName) {
        // Check if File exists
        struct stat buf;
        if(stat(fileName.c_str(),&buf)!=0){
            return -1; // File does not exist
        }
        
        // Destroy the file
        if (remove(fileName.c_str()) == 0) {
            return 0;
        }
        return -1;
    }

    RC PagedFileManager::openFile(const std::string &fileName, FileHandle &fileHandle) {

        // Error 1: File not created
        struct stat buf;
        if(stat(fileName.c_str(),&buf)!=0){
            return -1; // File does not exist
        }

        //Errors: If FileHandle is already pointing to some other file fail
        // Expectation: the fd must not already pointing to any other file
        if(fileHandle.fd!=nullptr){
            return -1;
        }

        fileHandle.fd=fopen(fileName.c_str(),"rb+"); // Must be rb+ to allow writing!
        if(fileHandle.fd==nullptr){
            return -1; // Failed to open file
        }

        // Get stats of the file 
        fseek(fileHandle.fd,0,SEEK_SET);
        fread(&fileHandle.readPageCounter,sizeof(unsigned int),1,fileHandle.fd);     
        fread(&fileHandle.writePageCounter,sizeof(unsigned int),1,fileHandle.fd);
        fread(&fileHandle.appendPageCounter,sizeof(unsigned int),1,fileHandle.fd);
        fseek(fileHandle.fd,0,SEEK_SET);

        return 0;
    }

    RC PagedFileManager::closeFile(FileHandle &fileHandle) {
        // If it's not pointing to any file, return an error
        if (fileHandle.fd == nullptr) {
            return -1;
        }

        // Push the stats to the first page
        fseek(fileHandle.fd,0,SEEK_SET);
        fwrite(&fileHandle.readPageCounter,sizeof(unsigned int),1,fileHandle.fd);
        fwrite(&fileHandle.writePageCounter,sizeof(unsigned int),1,fileHandle.fd);
        fwrite(&fileHandle.appendPageCounter,sizeof(unsigned int),1,fileHandle.fd);
        if(fflush(fileHandle.fd)!=0){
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

        int seekPage = fseek(this->fd, (pageNum+1) * PAGE_SIZE, SEEK_SET);
        if (seekPage != 0) {
            return -1;
        }
        size_t readSize = fread(data, PAGE_SIZE,1, this->fd);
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
        if(getNumberOfPages()<pageNum){
            return -1;
        }

        int seekPage = fseek(this->fd, (pageNum+1) * PAGE_SIZE, SEEK_SET);
        if (seekPage != 0) {
            return -1;
        }
        size_t writeSize = fwrite(data, PAGE_SIZE, 1, this->fd);
        if (writeSize != 1) {
            return -1;
        }
        this->writePageCounter += 1;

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
        return (ftell(this->fd)/PAGE_SIZE) - 1; // Skip the statsPage
    }

    RC FileHandle::collectCounterValues(unsigned &readPageCount, unsigned &writePageCount, unsigned &appendPageCount) {
        readPageCount = this->readPageCounter;
        writePageCount = this->writePageCounter;
        appendPageCount = this->appendPageCounter;
        return 0;
    }

} // namespace PeterDB