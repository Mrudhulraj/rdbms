#include "../include/pf_manager.h"
#include <cstdio>

PagedFileManager& PagedFileManager::instance(){
    static PagedFileManager instance;
    return instance;
}


RC PagedFileManager::createFile(const std::string &fileName){

    FILE *fd= fopen(fileName.c_str(),"w+"); //creates file if present truncates the data in the file
    
    // Error handle if failed to create the file
    if(fd == NULL){
        return -1;
    }
    return 0;
}

// TODO: FileHandle not defined yet so wait
RC PagedFileManager::closeFile(FileHandle &fileHandle){
    // if(fileHandle.== NULL){
    //     return 0; // The file desocriptor is not present so clear
    // }
    return 0;
}
    
RC PagedFileManager::destroyFile(const std::string &fileName){
    // We have to close before destroying for now we will destroy

    // First solve the issue of checking if file is there and then delete it
    int result = remove(fileName.c_str());
    return result;
}

RC PagedFileManager::openFile(const std::string &fileName, FileHandle &fileHandle){
    return 0; 
}
    
    

PagedFileManager::PagedFileManager(){
}

PagedFileManager::~PagedFileManager(){
}
