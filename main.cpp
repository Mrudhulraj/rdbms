#include <iostream>
#include "pf_manager.h"
#include "file_handler.h"

int main(){

    PagedFileManager &page_mgr = PagedFileManager::instance();

    const std::string fileName = "help.txt";
    // page_mgr.createFile(fileName);
    page_mgr.destroyFile(fileName);
    return 0;
}