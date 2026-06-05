#include "src/include/rbfm.h"
#include <cmath>
#include <cstring>
#include <iostream>
#include <unordered_map>
#include <vector>
#include <algorithm>
#include "limits.h"

static std::unordered_map<std::string, std::vector<uint16_t>> freeSpaceCache;

const unsigned SLOT_SIZE = 4;
const unsigned PAGE_FOOTER_SIZE = 4;

static int getNullIndicatorSize(int numFields) {
    return (int)ceil((double)numFields / 8.0);
}

static bool isFieldNull(const void *nullIndicator, int i) {
    auto *indicator = (const unsigned char *)nullIndicator;
    return (indicator[i / 8] & (1 << (7 - (i % 8)))) != 0;
}


static int computeRecordSize(const std::vector<PeterDB::Attribute> &rd, const void *data) {
    int nullSize = getNullIndicatorSize(rd.size());
    int offset = nullSize;
    auto *bytes = (const unsigned char *)data;
    for (size_t i = 0; i < rd.size(); i++) {
        if (!isFieldNull(data, i)) {
            if (rd[i].type == PeterDB::TypeInt || rd[i].type == PeterDB::TypeReal) {
                offset += 4;
            } else {
                int len; memcpy(&len, bytes + offset, 4);
                offset += 4 + len;
            }
        }
    }
    return offset;
}

static int getInternalSize(const std::vector<PeterDB::Attribute> &rd, const void *data) {
    int numFields = rd.size();
    int nullSize = getNullIndicatorSize(numFields);
    int apiOffset = nullSize;
    int internalSize = 2 + nullSize + numFields * 2;
    for (int i = 0; i < numFields; i++) {
        if (!isFieldNull(data, i)) {
            if (rd[i].type == PeterDB::TypeInt || rd[i].type == PeterDB::TypeReal) {
                internalSize += 4;
                apiOffset += 4;
            } else {
                int len; memcpy(&len, (char*)data + apiOffset, 4);
                internalSize += len;
                apiOffset += 4 + len;
            }
        }
    }
    return internalSize;
}

static void encodeRecord(const std::vector<PeterDB::Attribute> &rd, const void *data, void *buffer) {
    uint16_t numFields = rd.size();
    int nullSize = getNullIndicatorSize(numFields);
    int apiOffset = nullSize;
    memcpy(buffer, &numFields, 2);
    memcpy((char*)buffer + 2, data, nullSize);
    uint16_t *offsets = (uint16_t*)((char*)buffer + 2 + nullSize);
    int currentOff = 2 + nullSize + numFields * 2;
    for (int i = 0; i < numFields; i++) {
        if (!isFieldNull(data, i)) {
            if (rd[i].type == PeterDB::TypeInt || rd[i].type == PeterDB::TypeReal) {
                memcpy((char*)buffer + currentOff, (char*)data + apiOffset, 4);
                currentOff += 4;
                apiOffset += 4;
            } else {
                int len; memcpy(&len, (char*)data + apiOffset, 4);
                memcpy((char*)buffer + currentOff, (char*)data + apiOffset + 4, len);
                currentOff += len;
                apiOffset += 4 + len;
            }
        }
        offsets[i] = (uint16_t)currentOff;
    }
}

static void decodeRecord(const std::vector<PeterDB::Attribute> &rd, const void *buffer, void *data) {
    uint16_t numFields; memcpy(&numFields, buffer, 2);
    int nullSize = getNullIndicatorSize(numFields);
    memcpy(data, (char*)buffer + 2, nullSize);
    int apiOffset = nullSize;
    for (int i = 0; i < numFields; i++) {
        if (!isFieldNull(data, i)) {
            uint16_t start, end;
            if (i == 0) {
                start = 2 + nullSize + numFields * 2;
            } else {
                memcpy(&start, (char*)buffer + 2 + nullSize + (i - 1) * 2, 2);
            }
            memcpy(&end, (char*)buffer + 2 + nullSize + i * 2, 2);
            int fieldLen = end - start;
            if (rd[i].type == PeterDB::TypeInt || rd[i].type == PeterDB::TypeReal) {
                memcpy((char*)data + apiOffset, (char*)buffer + start, 4);
                apiOffset += 4;
            } else {
                memcpy((char*)data + apiOffset, &fieldLen, 4);
                memcpy((char*)data + apiOffset + 4, (char*)buffer + start, fieldLen);
                apiOffset += 4 + fieldLen;
            }
        }
    }
}

static void readSlot(const unsigned char *page, unsigned short slotNum, uint16_t &offset, uint16_t &length) {
    int loc = PAGE_SIZE - PAGE_FOOTER_SIZE - ((slotNum + 1) * SLOT_SIZE);
    memcpy(&offset, page + loc, 2);
    memcpy(&length, page + loc + 2, 2);
}


static void writeSlot(unsigned char *page, unsigned short slotNum, uint16_t offset, uint16_t length) {
    int loc = PAGE_SIZE - PAGE_FOOTER_SIZE - ((slotNum + 1) * SLOT_SIZE);
    memcpy(page + loc, &offset, 2);
    memcpy(page + loc + 2, &length, 2);
}

static uint16_t getSlotCount(const unsigned char *page) {
    uint16_t sc; memcpy(&sc, page + PAGE_SIZE - 2, 2); return sc;
}

static uint16_t getFreeSpacePtr(const unsigned char *page) {
    uint16_t fp; memcpy(&fp, page + PAGE_SIZE - 4, 2); return fp;
}

static void setSlotCount(unsigned char *page, uint16_t sc) {
    memcpy(page + PAGE_SIZE - 2, &sc, 2);
}

static void setFreeSpacePtr(unsigned char *page, uint16_t fp) {
    memcpy(page + PAGE_SIZE - 4, &fp, 2);
}

static int resolveRID(PeterDB::FileHandle &fh, const PeterDB::RID &rid,
                      unsigned &actualPage, unsigned short &actualSlot, unsigned char *pageData) {
    actualPage = rid.pageNum;
    actualSlot = rid.slotNum;
    for (int hops = 0; hops < 100; hops++) {
        if (actualPage >= fh.getNumberOfPages()) return -1;
        if (fh.readPage(actualPage, pageData) != 0) return -1;
        uint16_t sc = getSlotCount(pageData);
        if (actualSlot >= sc) return -1;
        uint16_t off, len;
        readSlot(pageData, actualSlot, off, len);
        if (off == PeterDB::DELETED_MARKER && len == 0) return -1;
        if (off == PeterDB::TOMBSTONE_MARKER) {

            unsigned fwdPage;
            unsigned short fwdSlot;
            memcpy(&fwdPage, pageData + len, 4);
            memcpy(&fwdSlot, pageData + len + 4, 2);
            actualPage = fwdPage;
            actualSlot = fwdSlot;
            continue;
        }
        return 0;
    }
    return -1;
}

namespace PeterDB {

    RecordBasedFileManager &RecordBasedFileManager::instance() {
        static RecordBasedFileManager _rbf_manager = RecordBasedFileManager();
        return _rbf_manager;
    }

    RecordBasedFileManager::RecordBasedFileManager() = default;
    RecordBasedFileManager::~RecordBasedFileManager() = default;
    RecordBasedFileManager::RecordBasedFileManager(const RecordBasedFileManager &) = default;
    RecordBasedFileManager &RecordBasedFileManager::operator=(const RecordBasedFileManager &) = default;

    RC RecordBasedFileManager::createFile(const std::string &fileName) {
        return PagedFileManager::instance().createFile(fileName);
    }
    RC RecordBasedFileManager::destroyFile(const std::string &fileName) {
        freeSpaceCache.erase(fileName);
        return PagedFileManager::instance().destroyFile(fileName);
    }
    RC RecordBasedFileManager::openFile(const std::string &fileName, FileHandle &fileHandle) {
        return PagedFileManager::instance().openFile(fileName, fileHandle);
    }
    RC RecordBasedFileManager::closeFile(FileHandle &fileHandle) {
        return PagedFileManager::instance().closeFile(fileHandle);
    }

    int RecordBasedFileManager::getRecordSize(const std::vector<Attribute> &rd, const void *data) {
        return computeRecordSize(rd, data);
    }

    static uint16_t getActualSpaceConsumed(const unsigned char *pageData, uint16_t sc, uint16_t off, uint16_t fsp) {
        uint16_t nextOff = fsp;
        for (unsigned short s = 0; s < sc; s++) {
            uint16_t sOff, sLen;
            readSlot(pageData, s, sOff, sLen);
            if (sOff == DELETED_MARKER) continue;
            if (sOff == TOMBSTONE_MARKER) {
                if (sLen > off && sLen < nextOff) nextOff = sLen;
            } else {
                if (sOff > off && sOff < nextOff) nextOff = sOff;
            }
        }
        return nextOff - off;
    }

    RC RecordBasedFileManager::insertRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor,
                                            const void *data, RID &rid) {
        int internalSize = getInternalSize(recordDescriptor, data);
        int spaceNeeded = std::max(6, internalSize);
        unsigned numPages = fileHandle.getNumberOfPages();
        unsigned targetPage = (unsigned)-1;
        unsigned char pageData[PAGE_SIZE];
        uint16_t freeSpacePtr = 0, slotCount = 0;

        if (numPages > 0) {
            fileHandle.readPage(numPages - 1, pageData);
            slotCount = getSlotCount(pageData);
            freeSpacePtr = getFreeSpacePtr(pageData);
            int extraSlotSpace = SLOT_SIZE;
            for (unsigned short s = 0; s < slotCount; s++) {
                uint16_t off, len;
                readSlot(pageData, s, off, len);
                if (off == DELETED_MARKER && len == 0) {
                    extraSlotSpace = 0;
                    break;
                }
            }
            int availableSpace = PAGE_SIZE - freeSpacePtr - (slotCount * SLOT_SIZE) - PAGE_FOOTER_SIZE;
            if (availableSpace >= spaceNeeded + extraSlotSpace) {
                targetPage = numPages - 1;
            }
            if (!fileHandle.fileName.empty()) {
                if (freeSpaceCache[fileHandle.fileName].size() <= numPages - 1) {
                    freeSpaceCache[fileHandle.fileName].resize(numPages, 0xFFFF);
                }
                freeSpaceCache[fileHandle.fileName][numPages - 1] = (uint16_t)availableSpace;
            }
        }

        if (targetPage == (unsigned)-1) {
            unsigned limit = (numPages > 0) ? numPages - 1 : 0;
            auto &cache = freeSpaceCache[fileHandle.fileName];
            if (!fileHandle.fileName.empty() && cache.size() < limit) {
                cache.resize(limit, 0xFFFF);
            }
            for (unsigned i = 0; i < limit; i++) {
                if (!fileHandle.fileName.empty() && cache[i] != 0xFFFF && cache[i] < spaceNeeded) continue;

                fileHandle.readPage(i, pageData);
                slotCount = getSlotCount(pageData);
                freeSpacePtr = getFreeSpacePtr(pageData);
                int availableSpace = PAGE_SIZE - freeSpacePtr - (slotCount * SLOT_SIZE) - PAGE_FOOTER_SIZE;
                if (!fileHandle.fileName.empty()) cache[i] = (uint16_t)availableSpace;

                int extraSlotSpace = SLOT_SIZE;
                for (unsigned short s = 0; s < slotCount; s++) {
                    uint16_t off, len;
                    readSlot(pageData, s, off, len);
                    if (off == DELETED_MARKER && len == 0) { extraSlotSpace = 0; break; }
                }

                if (availableSpace >= spaceNeeded + extraSlotSpace) {
                    targetPage = i;
                    break;
                }
            }
        }

        if (targetPage == (unsigned)-1) {
            memset(pageData, 0, PAGE_SIZE);
            freeSpacePtr = 0;
            slotCount = 0;
            targetPage = numPages;
        }

        unsigned short useSlot = slotCount;
        for (unsigned short s = 0; s < slotCount; s++) {
            uint16_t off, len;
            readSlot(pageData, s, off, len);
            if (off == DELETED_MARKER && len == 0) { useSlot = s; break; }
        }

        freeSpacePtr = getFreeSpacePtr(pageData);
        encodeRecord(recordDescriptor, data, pageData + freeSpacePtr);
        writeSlot(pageData, useSlot, freeSpacePtr, (uint16_t)internalSize);
        freeSpacePtr += spaceNeeded;

        if (useSlot >= getSlotCount(pageData)) setSlotCount(pageData, useSlot + 1);
        setFreeSpacePtr(pageData, freeSpacePtr);

        if (targetPage == numPages) fileHandle.appendPage(pageData);
        else fileHandle.writePage(targetPage, pageData);

        if (!fileHandle.fileName.empty()) {
            if (freeSpaceCache[fileHandle.fileName].size() <= targetPage) {
                freeSpaceCache[fileHandle.fileName].resize(targetPage + 1, 0xFFFF);
            }
            freeSpaceCache[fileHandle.fileName][targetPage] = (uint16_t)(PAGE_SIZE - freeSpacePtr - (getSlotCount(pageData) * SLOT_SIZE) - PAGE_FOOTER_SIZE);
        }
        rid.pageNum = targetPage;
        rid.slotNum = useSlot;
        return 0;
    }

    RC RecordBasedFileManager::readRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor,
                                          const RID &rid, void *data) {
        unsigned char pageData[PAGE_SIZE];
        unsigned actualPage;
        unsigned short actualSlot;
        if (resolveRID(fileHandle, rid, actualPage, actualSlot, pageData) != 0) return -1;

        uint16_t off, len;
        readSlot(pageData, actualSlot, off, len);
        if (off == DELETED_MARKER || off == TOMBSTONE_MARKER) return -1;

        if (recordDescriptor.empty()) {
            memcpy(data, pageData + off, len);
        } else {
            decodeRecord(recordDescriptor, pageData + off, data);
        }
        return 0;
    }

    RC RecordBasedFileManager::readRawRecord(FileHandle &fileHandle, const RID &rid, void *data) {
        unsigned char pageData[PAGE_SIZE];
        unsigned actualPage;
        unsigned short actualSlot;
        if (resolveRID(fileHandle, rid, actualPage, actualSlot, pageData) != 0) return -1;

        uint16_t off, len;
        readSlot(pageData, actualSlot, off, len);
        if (off == DELETED_MARKER || off == TOMBSTONE_MARKER) return -1;
        memcpy(data, pageData + off, len);
        return 0;
    }

    RC RecordBasedFileManager::printRecord(const std::vector<Attribute> &recordDescriptor, const void *data,
                                           std::ostream &out) {
        int nullSize = getNullIndicatorSize(recordDescriptor.size());
        int offset = nullSize;
        auto *bytes = (const unsigned char *)data;
        for (size_t i = 0; i < recordDescriptor.size(); i++) {
            out << recordDescriptor[i].name << ": ";
            if (isFieldNull(data, i)) {
                out << "NULL";
            } else {
                if (recordDescriptor[i].type == TypeInt) {
                    int v; memcpy(&v, bytes + offset, 4); out << v; offset += 4;
                } else if (recordDescriptor[i].type == TypeReal) {
                    float v; memcpy(&v, bytes + offset, 4); out << v; offset += 4;
                } else {
                    int len; memcpy(&len, bytes + offset, 4); offset += 4;
                    std::string s((const char *)(bytes + offset), len); out << s; offset += len;
                }
            }
            if (i != recordDescriptor.size() - 1) out << ", ";
        }
        out << "\n";
        return 0;
    }

    RC RecordBasedFileManager::deleteRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor,
                                            const RID &rid) {
        unsigned char pageData[PAGE_SIZE];
        unsigned actualPage;
        unsigned short actualSlot;
        if (resolveRID(fileHandle, rid, actualPage, actualSlot, pageData) != 0) return -1;

        uint16_t off, len;
        readSlot(pageData, actualSlot, off, len);
        if (off == DELETED_MARKER) return -1;

        uint16_t sc = getSlotCount(pageData);
        uint16_t fsp = getFreeSpacePtr(pageData);
        uint16_t oldSpace = getActualSpaceConsumed(pageData, sc, off, fsp);

        uint16_t dataEnd = off + oldSpace;
        if (dataEnd < fsp) {
            memmove(pageData + off, pageData + dataEnd, fsp - dataEnd);
            for (unsigned short s = 0; s < sc; s++) {
                uint16_t sOff, sLen;
                readSlot(pageData, s, sOff, sLen);
                if (sOff == DELETED_MARKER) continue;
                if (sOff == TOMBSTONE_MARKER) {
                    if (sLen >= dataEnd) {
                        writeSlot(pageData, s, TOMBSTONE_MARKER, sLen - oldSpace);
                    }
                    continue;
                }
                if (sOff >= dataEnd) {
                    writeSlot(pageData, s, sOff - oldSpace, sLen);
                }
            }
        }
        fsp -= oldSpace;
        setFreeSpacePtr(pageData, fsp);

        writeSlot(pageData, actualSlot, DELETED_MARKER, 0);
        fileHandle.writePage(actualPage, pageData);

        if (rid.pageNum != actualPage || rid.slotNum != actualSlot) {
            unsigned char origPage[PAGE_SIZE];
            fileHandle.readPage(rid.pageNum, origPage);
            writeSlot(origPage, rid.slotNum, DELETED_MARKER, 0);
            fileHandle.writePage(rid.pageNum, origPage);
            if (!fileHandle.fileName.empty()) {
                if (freeSpaceCache[fileHandle.fileName].size() > rid.pageNum) {
                    freeSpaceCache[fileHandle.fileName][rid.pageNum] = 0xFFFF;
                }
            }
        }

        if (!fileHandle.fileName.empty()) {
            if (freeSpaceCache[fileHandle.fileName].size() > actualPage) {
                freeSpaceCache[fileHandle.fileName][actualPage] = 0xFFFF;
            }
        }
        return 0;
    }

    RC RecordBasedFileManager::updateRecord(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor,
                                            const void *data, const RID &rid) {
        unsigned char pageData[PAGE_SIZE];
        unsigned actualPage;
        unsigned short actualSlot;
        if (resolveRID(fileHandle, rid, actualPage, actualSlot, pageData) != 0) return -1;

        uint16_t oldOff, oldLen;
        readSlot(pageData, actualSlot, oldOff, oldLen);
        if (oldOff == DELETED_MARKER) return -1;

        int internalSize = getInternalSize(recordDescriptor, data);
        int spaceNeeded = std::max(6, internalSize);
        uint16_t sc = getSlotCount(pageData);
        uint16_t fsp = getFreeSpacePtr(pageData);
        uint16_t oldSpace = getActualSpaceConsumed(pageData, sc, oldOff, fsp);
        int availSpace = PAGE_SIZE - fsp - (sc * SLOT_SIZE) - PAGE_FOOTER_SIZE + oldSpace;

        if (spaceNeeded <= availSpace) {
            uint16_t dataEnd = oldOff + oldSpace;
            if (dataEnd < fsp) {
                memmove(pageData + oldOff, pageData + dataEnd, fsp - dataEnd);
                for (unsigned short s = 0; s < sc; s++) {
                    if (s == actualSlot) continue;
                    uint16_t sOff, sLen;
                    readSlot(pageData, s, sOff, sLen);
                    if (sOff == DELETED_MARKER) continue;
                    if (sOff == TOMBSTONE_MARKER) {
                        if (sLen >= dataEnd) writeSlot(pageData, s, TOMBSTONE_MARKER, (uint16_t)(sLen - oldSpace));
                    } else if (sOff >= dataEnd) {
                        writeSlot(pageData, s, (uint16_t)(sOff - oldSpace), sLen);
                    }
                }
            }
            fsp -= oldSpace;
            encodeRecord(recordDescriptor, data, pageData + fsp);
            writeSlot(pageData, actualSlot, fsp, (uint16_t)internalSize);
            fsp += spaceNeeded;
            setFreeSpacePtr(pageData, fsp);
            fileHandle.writePage(actualPage, pageData);
        } else {
            uint16_t dataEnd = oldOff + oldSpace;
            if (dataEnd < fsp) {
                memmove(pageData + oldOff, pageData + dataEnd, fsp - dataEnd);
                for (unsigned short s = 0; s < sc; s++) {
                    if (s == actualSlot) continue;
                    uint16_t sOff, sLen;
                    readSlot(pageData, s, sOff, sLen);
                    if (sOff == DELETED_MARKER) continue;
                    if (sOff == TOMBSTONE_MARKER) {
                        if (sLen >= dataEnd) writeSlot(pageData, s, TOMBSTONE_MARKER, (uint16_t)(sLen - oldSpace));
                    } else if (sOff >= dataEnd) {
                        writeSlot(pageData, s, (uint16_t)(sOff - oldSpace), sLen);
                    }
                }
            }
            fsp -= oldSpace;
            setFreeSpacePtr(pageData, fsp);
            writeSlot(pageData, actualSlot, DELETED_MARKER, 0);
            fileHandle.writePage(actualPage, pageData);

            RID newRid;
            insertRecord(fileHandle, recordDescriptor, data, newRid);

            fileHandle.readPage(actualPage, pageData);
            fsp = getFreeSpacePtr(pageData);
            uint16_t fwdPos = fsp;
            memcpy(pageData + fwdPos, &newRid.pageNum, 4);
            memcpy(pageData + fwdPos + 4, &newRid.slotNum, 2);
            fsp += 6;
            setFreeSpacePtr(pageData, fsp);
            writeSlot(pageData, actualSlot, TOMBSTONE_MARKER, fwdPos);
            fileHandle.writePage(actualPage, pageData);

            if (rid.pageNum != actualPage || rid.slotNum != actualSlot) {
                unsigned char origPage[PAGE_SIZE];
                fileHandle.readPage(rid.pageNum, origPage);
                uint16_t oOff, oLen; readSlot(origPage, rid.slotNum, oOff, oLen);
                memcpy(origPage + oLen, &newRid.pageNum, 4);
                memcpy(origPage + oLen + 4, &newRid.slotNum, 2);
                fileHandle.writePage(rid.pageNum, origPage);
            }
        }

        if (!fileHandle.fileName.empty() && freeSpaceCache[fileHandle.fileName].size() > actualPage) {
            freeSpaceCache[fileHandle.fileName][actualPage] = 0xFFFF;
        }

        return 0;
    }

    RC RecordBasedFileManager::readAttribute(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor,
                                             const RID &rid, const std::string &attributeName, void *data) {
        unsigned char record[PAGE_SIZE];
        if (readRawRecord(fileHandle, rid, record) != 0) return -1;

        uint16_t numFields; memcpy(&numFields, record, 2);
        int nullSize = getNullIndicatorSize(numFields);
        uint16_t *offsets = (uint16_t*)(record + 2 + nullSize);

        for (uint16_t i = 0; i < numFields; i++) {
            if (recordDescriptor[i].name == attributeName) {
                unsigned char *out = (unsigned char *)data;
                if (isFieldNull(record + 2, i)) {
                    out[0] = 0x80;
                } else {
                    out[0] = 0x00;
                    uint16_t start = (i == 0) ? (uint16_t)(2 + nullSize + numFields * 2) : offsets[i-1];
                    uint16_t end = offsets[i];
                    int fieldLen = end - start;
                    if (recordDescriptor[i].type == TypeVarChar) {
                        memcpy(out + 1, &fieldLen, 4);
                        memcpy(out + 5, record + start, fieldLen);
                    } else {
                        memcpy(out + 1, record + start, 4);
                    }
                }
                return 0;
            }
        }
        return -1;
    }

    RC RecordBasedFileManager::scan(FileHandle &fileHandle, const std::vector<Attribute> &recordDescriptor,
                                    const std::string &conditionAttribute, const CompOp compOp, const void *value,
                                    const std::vector<std::string> &attributeNames,
                                    RBFM_ScanIterator &rbfm_ScanIterator) {
        std::string fileName;
        rbfm_ScanIterator.fileHandle = &fileHandle;
        rbfm_ScanIterator.recordDescriptor = recordDescriptor;
        rbfm_ScanIterator.conditionAttribute = conditionAttribute;
        rbfm_ScanIterator.compOp = compOp;
        rbfm_ScanIterator.attributeNames = attributeNames;
        rbfm_ScanIterator.currentPageNum = 0;
        rbfm_ScanIterator.currentSlotNum = 0;
        rbfm_ScanIterator.isOpen = true;

        if (value != nullptr && compOp != NO_OP && !conditionAttribute.empty()) {
            for (auto &attr : recordDescriptor) {
                if (attr.name == conditionAttribute) {
                    if (attr.type == TypeInt || attr.type == TypeReal) {
                        rbfm_ScanIterator.value.resize(4);
                        memcpy(rbfm_ScanIterator.value.data(), value, 4);
                    } else {
                        int len; memcpy(&len, value, 4);
                        rbfm_ScanIterator.value.resize(4 + len);
                        memcpy(rbfm_ScanIterator.value.data(), value, 4 + len);
                    }
                    rbfm_ScanIterator.hasValue = true;
                    break;
                }
            }
        } else {
            rbfm_ScanIterator.hasValue = false;
            rbfm_ScanIterator.value.clear();
        }
        return 0;
    }

    static bool compareValues(AttrType type, const void *fieldVal, CompOp op, const void *condVal) {
        if (op == NO_OP) return true;
        int cmp = 0;
        if (type == TypeInt) {
            int a, b; memcpy(&a, fieldVal, 4); memcpy(&b, condVal, 4);
            cmp = (a < b) ? -1 : (a > b) ? 1 : 0;
        } else if (type == TypeReal) {
            float a, b; memcpy(&a, fieldVal, 4); memcpy(&b, condVal, 4);
            cmp = (a < b) ? -1 : (a > b) ? 1 : 0;
        } else {
            int lenA, lenB;
            memcpy(&lenA, fieldVal, 4);
            memcpy(&lenB, condVal, 4);
            int minLen = std::min(lenA, lenB);
            cmp = memcmp((char *)fieldVal + 4, (char *)condVal + 4, minLen);
            if (cmp == 0) cmp = (lenA < lenB) ? -1 : (lenA > lenB) ? 1 : 0;
        }
        switch (op) {
            case EQ_OP: return cmp == 0;
            case LT_OP: return cmp < 0;
            case LE_OP: return cmp <= 0;
            case GT_OP: return cmp > 0;
            case GE_OP: return cmp >= 0;
            case NE_OP: return cmp != 0;
            default: return true;
        }
    }


    static void projectRecord(const std::vector<Attribute> &rd,
                              const std::vector<std::string> &projAttrs,
                              const void *record, void *output) {
        int numProj = projAttrs.size();
        int outNullSize = getNullIndicatorSize(numProj);
        auto *outBytes = (unsigned char *)output;
        memset(outBytes, 0, outNullSize);
        int outOffset = outNullSize;

        for (int p = 0; p < numProj; p++) {

            uint16_t numFields; memcpy(&numFields, record, 2);
            int nullSize = getNullIndicatorSize(numFields);
            bool found = false;
            for (size_t i = 0; i < rd.size(); i++) {
                if (rd[i].name == projAttrs[p]) {
                    if (isFieldNull((char*)record + 2, i)) {
                        outBytes[p / 8] |= (1 << (7 - (p % 8)));
                    } else {
                        uint16_t start, end;
                        if (i == 0) {
                            start = 2 + nullSize + numFields * 2;
                        } else {
                            memcpy(&start, (char*)record + 2 + nullSize + (i - 1) * 2, 2);
                        }
                        memcpy(&end, (char*)record + 2 + nullSize + i * 2, 2);
                        int fieldLen = end - start;
                        if (rd[i].type == TypeInt || rd[i].type == TypeReal) {
                            memcpy(outBytes + outOffset, (const unsigned char *)record + start, 4);
                            outOffset += 4;
                        } else {
                            memcpy(outBytes + outOffset, &fieldLen, 4);
                            memcpy(outBytes + outOffset + 4, (const unsigned char *)record + start, fieldLen);
                            outOffset += 4 + fieldLen;
                        }
                    }
                    found = true;
                    break;
                }
            }
            if (!found) {
                outBytes[p / 8] |= (1 << (7 - (p % 8)));
            }
        }
    }

    RC RBFM_ScanIterator::getNextRecord(RID &rid, void *data) {
        if (!isOpen || fileHandle == nullptr) return RBFM_EOF;
        unsigned char pageData[PAGE_SIZE];
        unsigned char record[PAGE_SIZE];

        unsigned totalPages = fileHandle->getNumberOfPages();

        while (currentPageNum < totalPages) {
            if (fileHandle->readPage(currentPageNum, pageData) != 0) {
                currentPageNum++;
                currentSlotNum = 0;
                continue;
            }
            uint16_t sc = getSlotCount(pageData);
            while (currentSlotNum < sc) {
                uint16_t off, len;
                readSlot(pageData, currentSlotNum, off, len);

                if (off == DELETED_MARKER || off == TOMBSTONE_MARKER) {
                    currentSlotNum++;
                    continue;
                }


                memcpy(record, pageData + off, len);


                bool passes = true;
                if (compOp != NO_OP && hasValue && !conditionAttribute.empty()) {
                    uint16_t numFields; memcpy(&numFields, record, 2);
                    int nullSize = getNullIndicatorSize(numFields);
                    bool condFound = false;
                    for (size_t i = 0; i < recordDescriptor.size(); i++) {
                        if (recordDescriptor[i].name == conditionAttribute) {
                            if (isFieldNull(record + 2, i)) {
                                passes = false;
                            } else {
                                uint16_t start, end;
                                if (i == 0) start = 2 + nullSize + numFields * 2;
                                else memcpy(&start, record + 2 + nullSize + (i - 1) * 2, 2);
                                memcpy(&end, record + 2 + nullSize + i * 2, 2);
                                int fieldLen = end - start;

                                if (recordDescriptor[i].type == TypeVarChar) {
                                    unsigned char vbuf[PAGE_SIZE];
                                    memcpy(vbuf, &fieldLen, 4);
                                    memcpy(vbuf + 4, record + start, fieldLen);
                                    passes = compareValues(recordDescriptor[i].type, vbuf, compOp, value.data());
                                } else {
                                    passes = compareValues(recordDescriptor[i].type, record + start, compOp, value.data());
                                }
                            }
                            condFound = true;
                            break;
                        }
                    }
                    if (!condFound) passes = false;
                }

                if (passes) {
                    rid.pageNum = currentPageNum;
                    rid.slotNum = currentSlotNum;
                    if (recordDescriptor.empty() && attributeNames.empty()) {
                        memcpy(data, record, len);
                    } else {
                        projectRecord(recordDescriptor, attributeNames, record, data);
                    }
                    currentSlotNum++;
                    return 0;
                }
                currentSlotNum++;
            }
            currentPageNum++;
            currentSlotNum = 0;
        }
        return RBFM_EOF;
    }

    RC RBFM_ScanIterator::close() {

        fileHandle = nullptr;
        isOpen = false;
        currentPageNum = 0;
        currentSlotNum = 0;
        return 0;
    }

    int RecordBasedFileManager::getAttrPos(const std::vector<Attribute> &recordDescriptor, char* recordData, short id){
        short int flag_size = std::ceil( static_cast<double>(recordDescriptor.size()) /CHAR_BIT);
        auto indexPos = recordData+FIELD_NUM_SIZE+flag_size;
        auto attrIndexPos = indexPos+INDEX_SIZE*id;
        int offset = 0;
        memcpy(&offset, attrIndexPos, INDEX_SIZE);
        return offset;
    }

    Record::Record(const std::vector<Attribute> &recordDescriptor, const void *val, RID &rid) {
        fieldNum = recordDescriptor.size();
        flag = (char*)val;
        buildRecord(recordDescriptor, val);
    }

    Record::~Record() {
        this->size = 0;
//        delete [] data;
//        delete [] index;
    }

    bool Record::isNull(int fieldNum) {
        int bytes = fieldNum / CHAR_BIT;
        int bits = fieldNum % CHAR_BIT;

        return flag[bytes] >> (7 - bits) & 1;
    }
    void Record::buildRecord(const std::vector<Attribute> &descriptor, const void* value) {
        short int flag_size = std::ceil( static_cast<double>(descriptor.size()) /CHAR_BIT);
        char* ptr = (char*)value+flag_size;
        short int offset = FIELD_NUM_SIZE+flag_size + INDEX_SIZE * fieldNum;
        short int totalSize = 0;
        index = new short [fieldNum];
        memset(index, 0, sizeof(short)*fieldNum);
        for (int i = 0; i < fieldNum; ++i) {
            index[i] = offset + totalSize;
            if ( descriptor[i].type == TypeInt && !isNull(i) ) {
                totalSize+=sizeof(int);
                ptr+=sizeof(int);
            }
            else if (descriptor[i].type == TypeReal && !isNull(i)) {
                totalSize+=sizeof(float);
                ptr += sizeof(float);
            }
            else if (descriptor[i].type == TypeVarChar && !isNull(i)) {
                int varCharSize;
                memcpy(&varCharSize, ptr, sizeof(int));
                ptr +=  sizeof(int) + varCharSize;
                totalSize += sizeof(int) + varCharSize;
            }
        }

        size = sizeof(short int)+flag_size + INDEX_SIZE*fieldNum + totalSize;
        data = new char [size];
        memset(data, 0, size);
        short int recordOffset = 0;
        // # of fields
        memcpy(data+recordOffset, &fieldNum, FIELD_NUM_SIZE);
        recordOffset += FIELD_NUM_SIZE;

        // Indicator
        memcpy(data + recordOffset, value, flag_size);
        recordOffset += flag_size;

        // indexing
        memcpy(data + recordOffset, index, INDEX_SIZE * fieldNum);
        recordOffset += INDEX_SIZE * fieldNum;

        // content
        memcpy(data + recordOffset, (char*)value+flag_size, totalSize);
    }

    void Record::getData(std::vector<Attribute> &descriptor, char* data) {
        short int flag_size = std::ceil( static_cast<double>(descriptor.size()) /CHAR_BIT);
        auto offset = FIELD_NUM_SIZE+flag_size+INDEX_SIZE*this->fieldNum;
        memcpy(data, this->data+FIELD_NUM_SIZE, flag_size);
        memcpy(data+flag_size, this->data+offset, size-offset);
    }

    void Record::getAttribute(std::string attrName, std::vector<Attribute> attrs, char *data) {
        int id=0;
        RecordBasedFileManager& rbfm = RecordBasedFileManager::instance();
        for(;id<attrs.size();id++){
            if(attrs[id].name==attrName)break;
        }
        if(!isNull(id)){
            int offset = rbfm.getAttrPos(attrs, this->data, id);
            auto attrPos = this->data+offset;
            switch (attrs.at(id).type) {
                case TypeInt:
                case TypeReal:
                {
                    memcpy((char*)data+1, attrPos, sizeof(float));
                    return;
                }
                case TypeVarChar:
                {
                    int size = 0;
                    memcpy(&size, attrPos, sizeof(int));
                    memcpy((char*)data+1, &size, sizeof(int));
                    memcpy((char*)data+1+sizeof(int), attrPos+sizeof(int), size);
                    return;
                }
            }
        }
        char null = -128;
        memcpy(data, &null, sizeof(char));
    }


} // namespace PeterDB
