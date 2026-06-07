#include <cmath>
#include <iostream>
#include "src/include/qe.h"
#include <cstring>
#include <climits>
#include <algorithm>

namespace PeterDB {
    Filter::Filter(Iterator *input, const Condition &condition) {
        this->iter = input;
        this->condition = condition;
    }

    Filter::~Filter() {

    }

    RC Filter::getNextTuple(void *data) {
        while(iter->getNextTuple(data)!=-1){
            if(isMatch((char*)data))return 0;
        }
        return QE_EOF;
    }

    RC Filter::getAttributes(std::vector<Attribute> &attrs) const {
        return iter->getAttributes(attrs);
    }

    bool Filter::isMatch(char *data) {
        std::vector<Attribute> attrs;
        iter->getAttributes(attrs);

        int pivot = std::ceil(static_cast<double>(attrs.size()) / CHAR_BIT);
        char* nullBytes = new char[pivot];
        memset(nullBytes, 0, pivot);
        memcpy(nullBytes, data, pivot);

        if(condition.bRhsIsAttr == false) {
            for(int i = 0; i < (int)attrs.size(); i++) {
                bool fieldIsNull = Tool::isNull(i, nullBytes);

                if(attrs[i].name == condition.lhsAttr) {
                    // The condition attribute is null — no comparison possible
                    if(fieldIsNull) {
                        delete[] nullBytes;
                        return false;
                    }
                    break;  // found it, pivot is at the right position
                }

                // Not the target attribute — advance pivot only if not null
                if(!fieldIsNull) {
                    if(attrs[i].type == TypeVarChar) {
                        int strLength;
                        memcpy(&strLength, data + pivot, sizeof(int));
                        pivot += sizeof(int) + strLength;
                    } else {
                        pivot += sizeof(int);
                    }
                }
            }

            char* key = new char[PAGE_SIZE];
            memset(key, 0, PAGE_SIZE);
            if(condition.rhsValue.type == TypeVarChar) {
                int strLength;
                memcpy(&strLength, data + pivot, sizeof(int));
                memcpy(key, data + pivot, strLength + sizeof(int));
            } else {
                memcpy(key, data + pivot, sizeof(int));
            }
            bool satisfy = isCompareSatisfy(key);
            delete[] key;
            delete[] nullBytes;
            return satisfy;
        }

        delete[] nullBytes;
        return false;
    }

    bool Filter::isCompareSatisfy(char *key) {
        if (condition.op == NO_OP) return true;

        switch (condition.rhsValue.type) {
            case TypeInt:
            {
                int val = *(int*)key;
                int cond = *(int*)this->condition.rhsValue.data;
                switch (this->condition.op) {
                    case EQ_OP: return val == cond;
                    case LT_OP: return val < cond;
                    case LE_OP: return val <= cond;
                    case GT_OP: return val > cond;
                    case GE_OP: return val >= cond;
                    case NE_OP: return val != cond;
                    default: return false;
                }
            }
            case TypeReal:
            {
                float val = *(float *)key;
                float cond = *(float *)this->condition.rhsValue.data;
                switch (this->condition.op) {
                    case EQ_OP: return fabs(val-cond)<FLOAT_DIFF;
                    case LT_OP: return val < cond;
                    case LE_OP: return val <= cond;
                    case GT_OP: return val > cond;
                    case GE_OP: return val >= cond;
                    case NE_OP: return (val-cond)>FLOAT_DIFF;
                    default: return false;
                }
            }
            case TypeVarChar:
            {
                unsigned keyLen = *(unsigned* )key;
                unsigned condLen = *(unsigned *)this->condition.rhsValue.data;
                char* keycmp = new char [keyLen+1];
                char* condcmp = new char [condLen+1];
                memcpy(keycmp, key+sizeof(int), keyLen);
                memcpy(condcmp, (char*)this->condition.rhsValue.data+sizeof(int), condLen);
                keycmp[keyLen] = '\0';
                condcmp[condLen] = '\0';


                auto res = strcmp(keycmp, condcmp);
                delete [] keycmp;
                delete [] condcmp;
                switch (this->condition.op) {
                    case EQ_OP: return res==0;
                    case LT_OP: return res<0;
                    case LE_OP: return res<=0;
                    case GT_OP: return res>0;
                    case GE_OP: return res>=0;
                    case NE_OP: return res!=0;
                }
            }
            default:
                std::cout<<"Error with the attribute type"<< std::endl;
                return false;
        }
    }

    Project::Project(Iterator *input, const std::vector<std::string> &attrNames) {
        iter = input;
        this->attrNames = attrNames;
        iter->getAttributes(attrs);
    }

    Project::~Project() {

    }

    RC Project::getNextTuple(void *data) {
        char* tuple = new char [PAGE_SIZE];
        memset(tuple, 0, PAGE_SIZE);
        if(iter->getNextTuple(tuple)==-1){
            delete [] tuple;
            return -1;
        }
        ProjectAttr* proAttrs = new ProjectAttr [attrNames.size()];
        int pivot = std::ceil( static_cast<double>(attrs.size()) /CHAR_BIT);
        char* nullBytes = new char [pivot];
        memset(nullBytes, 0, pivot);
        memcpy(nullBytes, tuple, pivot);

        int namePivot = std::ceil( static_cast<double>(attrNames.size()) /CHAR_BIT);
        char* nameNullBytes = new char [namePivot];
        memset(nameNullBytes, 0, namePivot);
        // memcpy(nameNullBytes, tuple, namePivot);
        // Find not-null attribute and its position in a record
        for (int i = 0; i < attrs.size(); ++i) {
            auto it = std::find(attrNames.begin(), attrNames.end(), attrs[i].name);
            int dis = std::distance(attrNames.begin(), it);
            if(Tool::isNull(i, nullBytes)){
                if(it!=attrNames.end()){
                    Tool::setNull(dis, nameNullBytes);
                }
                continue;
            }
            if(it!=attrNames.end()){
                proAttrs[dis] = {attrs[i], (unsigned)pivot};
            }

            int len = sizeof(int);
            if(attrs[i].type == TypeVarChar){
                memcpy(&len, tuple + pivot, sizeof(int));
                len += sizeof(int);
            }
            pivot += len;
        }

        // Build the returned data using the information previously found.
        for(int i = 0; i < attrNames.size(); i++){
            if(Tool::isNull(i, nameNullBytes)) continue;

            auto item = proAttrs[i];
            int len = sizeof(int);
            if(item.attr.type == TypeVarChar){
                memcpy(&len, tuple + item.pos, sizeof(int));
                len += sizeof(int);
            }
            memcpy((char*)data + namePivot, tuple + item.pos, len);
            namePivot += len;
        }
        // Copy the null indicator to the data
        memcpy(data, nameNullBytes, std::ceil( static_cast<double>(attrNames.size()) /CHAR_BIT));
        delete [] proAttrs;
        delete [] tuple;
        delete [] nullBytes;
        delete [] nameNullBytes;
        return 0;
    }

    RC Project::getAttributes(std::vector<Attribute> &attrs) const {
        attrs.clear();
        std::vector<Attribute> temp;
        iter->getAttributes(temp);
        for (std::string s : this->attrNames){
            for(Attribute attr : temp){
                if (attr.name == s){
                    attrs.push_back(attr);
                    break;
                }
            }
        }
        return 0;
    }

    BNLJoin::BNLJoin(Iterator *leftIn, TableScan *rightIn, const Condition &condition, const unsigned int numPages) {
        this->leftIter = leftIn;
        this->rightIter = rightIn;
        this->condition = condition;
        this->pageNum = numPages;
        this->mapSize = 0;

        this->leftIter->getAttributes(this->leftAttrs);
        this->rightIter->getAttributes(this->rightAttrs);

        this->leftData = new char [PAGE_SIZE];
        this->rightData = new char [PAGE_SIZE];
    }

    BNLJoin::~BNLJoin() {
        delete [] this->leftData;
        delete [] this->rightData;
    }

    // Use tupleBuffer to store the pairs of records
    // a map as the block buffer to find the matching pairs
    RC BNLJoin::getNextTuple(void *data) {
        RecordBasedFileManager& rbfm = RecordBasedFileManager::instance();
        while(true) {
            if(!tupleBuffer.empty()) {
                auto pair = tupleBuffer.back();
                char* tuple1 = new char [pair.first.getSize()];
                char* tuple2 = new char [pair.second.getSize()];
                memset(tuple1, 0, pair.first.getSize());
                memset(tuple2, 0, pair.second.getSize());
                pair.first.getData(leftAttrs, tuple1);
                pair.second.getData(rightAttrs, tuple2);
                Tool::mergeTwoTuple(leftAttrs, tuple1, pair.first.getSize(), rightAttrs, tuple2, pair.second.getSize(), data);
                tupleBuffer.pop_back();
                return 0;
            }

            while(mapSize < pageNum * PAGE_SIZE) {
                if(leftIter->getNextTuple(leftData) != QE_EOF) {
                    RID rid{0, 0};
                    Record record(leftAttrs, leftData, rid);

                    char* attrData = new char [PAGE_SIZE];
                    memset(attrData, 0, PAGE_SIZE);
                    record.getAttribute(condition.lhsAttr, leftAttrs, attrData);
                    char nullIndicator = attrData[0];
                    if(nullIndicator!=-128) {
                        Attribute targetAttr;
                        for(auto attr:leftAttrs){
                            if(attr.name==condition.lhsAttr){
                                targetAttr=attr;
                                break;
                            }
                        }
                        Key* key = new Key(attrData+1, targetAttr.type);
                        map[*key].push_back(record);
                        mapSize += record.getSize();
                    }
                    delete[] attrData;
                }
                else if(mapSize == 0) {
                    return QE_EOF;
                }
                else {
                    break;
                }
            }

            while(rightIter->getNextTuple(rightData) != QE_EOF) {
                RID rid{0,0};
                Record rightRecord(rightAttrs, rightData, rid);

                char* attrData = new char [PAGE_SIZE];
                memset(attrData, 0, PAGE_SIZE);
                rightRecord.getAttribute(condition.rhsAttr, rightAttrs, attrData);
                char nullIndicator = attrData[0];
                if(nullIndicator!=-128) {
                    Attribute targetAttr;
                    for(auto attr:leftAttrs){
                        if(attr.name==condition.lhsAttr){
                            targetAttr=attr;
                            break;
                        }
                    }
                    Key key(attrData+1, targetAttr.type);
                    if(map.find(key) != map.end()) {
                        for(int i=0;i<map[key].size();i++){
                            auto pair = new std::pair<Record, Record>(map[key][i], rightRecord);
                            tupleBuffer.push_back(*pair);
                        }
                    }
                }
                delete [] attrData;
            }

            this->map.clear();
            this->mapSize = 0;
            this->rightIter->setIterator();
        }
    }

    RC BNLJoin::getAttributes(std::vector<Attribute> &attrs) const {
        attrs.clear();
        for(auto &attr : this->leftAttrs) {
            attrs.push_back(attr);
        }

        for(auto &attr : this->rightAttrs) {
            attrs.push_back(attr);
        }
        return 0;
    }

    INLJoin::INLJoin(Iterator *leftIn, IndexScan *rightIn, const Condition &condition) {
        this->leftIter = leftIn;
        this->rightIter = rightIn;
        this->condition = condition;
        this->firstScan = true;

        this->leftIter->getAttributes(this->leftAttrs);
        this->rightIter->getAttributes(this->rightAttrs);
        // Avoid duplicate allocation and deallocation
        this->leftData = new char [PAGE_SIZE];
        this->rightData = new char [PAGE_SIZE];
    }

    INLJoin::~INLJoin() {
        delete [] this->leftData;
        delete [] this->rightData;
    }

    RC INLJoin::getNextTuple(void *data) {
        memset(rightData, 0, PAGE_SIZE);
        if(!this->firstScan && rightIter->getNextTuple(rightData) != QE_EOF) {
            // Compute API-format sizes, not internal Record sizes
            int leftSize  = RecordBasedFileManager::getRecordSize(leftAttrs,  leftData);
            int rightSize = RecordBasedFileManager::getRecordSize(rightAttrs, rightData);
            Tool::mergeTwoTuple(leftAttrs,  leftData,  leftSize,
                                rightAttrs, rightData, rightSize, data);
            return 0;
        }

        memset(this->leftData, 0, PAGE_SIZE);
        do {
            if(leftIter->getNextTuple(leftData) == QE_EOF) return QE_EOF;

            RID rid;
            char* leftAttrData = new char [PAGE_SIZE];
            memset(leftAttrData, 0, PAGE_SIZE);
            Record left(leftAttrs, leftData, rid);
            left.getAttribute(condition.lhsAttr, leftAttrs, leftAttrData);

            if ((unsigned char)leftAttrData[0] & 0x80) {
                delete[] leftAttrData;
                continue;
            }

            rightIter->setIterator(leftAttrData + 1, leftAttrData + 1, true, true);
            delete[] leftAttrData;
        } while(rightIter->getNextTuple(rightData) == QE_EOF);

        int leftSize  = RecordBasedFileManager::getRecordSize(leftAttrs,  leftData);
        int rightSize = RecordBasedFileManager::getRecordSize(rightAttrs, rightData);
        Tool::mergeTwoTuple(leftAttrs,  leftData,  leftSize,
                            rightAttrs, rightData, rightSize, data);
        this->firstScan = false;
        return 0;
    }

    RC INLJoin::getAttributes(std::vector<Attribute> &attrs) const {
        attrs.clear();
        for(auto attr:leftAttrs) {
            attrs.push_back(attr);
        }

        for(auto attr:rightAttrs) {
            attrs.push_back(attr);
        }
        return 0;
    }

    GHJoin::GHJoin(Iterator *leftIn, Iterator *rightIn, const Condition &condition, const unsigned int numPartitions) {
        this->leftIter = leftIn;
        this->rightIter = rightIn;
        this->condition = condition;
        this->numPartitions = numPartitions;

        RecordBasedFileManager &rbfm = RecordBasedFileManager::instance();
        std::string prefix = "ghj_" + std::to_string(reinterpret_cast<unsigned long long>(this)) + "_";
        for (unsigned i = 0; i < numPartitions; ++i) {
            rbfm.createFile(prefix + "L_" + std::to_string(i));
            rbfm.createFile(prefix + "R_" + std::to_string(i));
        }

        this->built = false;
        this->leftExhausted = false;

        this->leftIter->getAttributes(this->leftAttrs);
        this->rightIter->getAttributes(this->rightAttrs);

        this->leftData = new char[PAGE_SIZE];
        this->rightData = new char[PAGE_SIZE];
        memset(this->leftData, 0, PAGE_SIZE);
        memset(this->rightData, 0, PAGE_SIZE);

        // Build phase: load all left tuples into hash table
        char *keyData = new char[PAGE_SIZE];
        while (leftIter->getNextTuple(leftData) != QE_EOF) {
            memset(keyData, 0, PAGE_SIZE);
            RID rid;
            Record rec(leftAttrs, leftData, rid);

            rec.getAttribute(condition.lhsAttr, leftAttrs, keyData);
            unsigned char nullByte = *((unsigned char*)keyData);
            if (nullByte & 0x80) {
                continue;
            }

            Attribute joinAttr;
            bool found = false;
            for (auto &a : leftAttrs) {
                if (a.name == condition.lhsAttr) {
                    joinAttr = a;
                    found = true;
                    break;
                }
            }
            if (!found) continue;

            Key k((char*)keyData + 1, joinAttr.type);
            hashTable[k].push_back(rec);
        }

        delete[] keyData;
        this->rightIter->getAttributes(this->rightAttrs);
    }
    
    GHJoin::~GHJoin() {
        delete[] leftData;
        delete[] rightData;
        RecordBasedFileManager &rbfm = RecordBasedFileManager::instance();
        std::string prefix = "ghj_" + std::to_string(reinterpret_cast<unsigned long long>(this)) + "_";
        for (unsigned i = 0; i < numPartitions; ++i) {
            rbfm.destroyFile(prefix + "L_" + std::to_string(i));
            rbfm.destroyFile(prefix + "R_" + std::to_string(i));
        }
    }

    RC GHJoin::getNextTuple(void *data) {
        while (true) {
            if (!matchBuffer.empty()) {
                auto pr = matchBuffer.back();
                matchBuffer.pop_back();

                char *lbuf = new char[PAGE_SIZE];
                char *rbuf = new char[PAGE_SIZE];
                memset(lbuf, 0, PAGE_SIZE);
                memset(rbuf, 0, PAGE_SIZE);

                pr.first.getData(leftAttrs, lbuf);
                pr.second.getData(rightAttrs, rbuf);

                Tool::mergeTwoTuple(leftAttrs, lbuf, pr.first.getSize(),
                                    rightAttrs, rbuf, pr.second.getSize(),
                                    data);

                delete[] lbuf;
                delete[] rbuf;
                return 0;
            }

            if (rightIter->getNextTuple(rightData) == QE_EOF) {
                return QE_EOF;
            }

            RID rid;
            Record rightRec(rightAttrs, rightData, rid);

            char *keyData = new char[PAGE_SIZE];
            memset(keyData, 0, PAGE_SIZE);
            rightRec.getAttribute(condition.rhsAttr, rightAttrs, keyData);

            unsigned char nullByte = *((unsigned char*)keyData);
            if (nullByte & 0x80) {
                delete[] keyData;
                continue;
            }

            Attribute rightJoinAttr;
            bool found = false;
            for (auto &a : rightAttrs) {
                if (a.name == condition.rhsAttr) {
                    rightJoinAttr = a;
                    found = true;
                    break;
                }
            }
            if (!found) {
                delete[] keyData;
                return QE_EOF;
            }

            Key probeKey((char*)keyData + 1, rightJoinAttr.type);
            auto it = hashTable.find(probeKey);
            if (it != hashTable.end()) {
                for (auto &leftRec : it->second) {
                    matchBuffer.push_back(std::make_pair(leftRec, rightRec));
                }
            }

            delete[] keyData;
        }
    }

    RC GHJoin::getAttributes(std::vector<Attribute> &attrs) const {
        attrs.clear();
        for (auto &a : leftAttrs) attrs.push_back(a);
        for (auto &a : rightAttrs) attrs.push_back(a);
        return 0;
    }

    Aggregate::Aggregate(Iterator *input, const Attribute &aggAttr, AggregateOp op) {
        this->iter = input;
        this->aggAttr = aggAttr;
        this->op = op;
        this->done = false;
        this->count = 0;
        this->num = (op==MIN? std::numeric_limits<float>::max() : 0);
        this->groupAttr.length = -1;
    }

    Aggregate::Aggregate(Iterator *input, const Attribute &aggAttr, const Attribute &groupAttr, AggregateOp op) {
        this->iter = input;
        this->aggAttr = aggAttr;
        this->op = op;
        this->done = false;
        this->count = 0;
        this->num = (op==MIN? std::numeric_limits<float>::max() : 0);
        this->groupAttr = groupAttr;
        this->getAttributes(attributes);
        this->initGroupBy();
    }

    Aggregate::~Aggregate() {}

    RC Aggregate::getNextTuple(void *data) {
        if(this->groupAttr.length==-1){
            return this->getNext(data);
        } else {
            return this->getNextWithGroup(data);
        }
    }

    RC Aggregate::getNextWithGroup(void* data) {
        static auto iter = groupMap.begin();
        char* val = new char [PAGE_SIZE];
        while(iter!=groupMap.end()){
            memset(val, 0, PAGE_SIZE);
            int len = sizeof(int);
            if(groupAttr.type==TypeVarChar){
                memcpy(&len, iter->first.data, sizeof(int));
                len+=sizeof(int);
            }
            memcpy(val+1, iter->first.data, len);

            switch (op) {
                case SUM:
                case MIN:
                case MAX:
                {

                    char* aggVal = new char [sizeof(int)+1];
                    memset(aggVal, 0, sizeof(int)+1);
                    if(aggAttr.type==TypeInt){
                        int intNum = iter->second.second;
                        memcpy(aggVal+1, &intNum, sizeof(int));
                    }
                    else memcpy(aggVal+1, &iter->second.second, sizeof(int));
                    Tool::mergeTwoTuple({groupAttr}, val, len+1, {aggAttr}, aggVal, sizeof(int)+1, data);
                    delete [] val;
                    delete [] aggVal;
                    iter++;
                    return 0;
                }
                case COUNT:
                {
                    char* aggVal = new char [sizeof(int)+1];
                    memset(aggVal, 0, sizeof(int)+1);
                    memcpy(aggVal+1, &iter->second.first, sizeof(int));
                    Tool::mergeTwoTuple({groupAttr}, val, len+1, {aggAttr}, aggVal, sizeof(int)+1, data);
                    delete [] val;
                    delete [] aggVal;
                    iter++;
                    return 0;
                }
                case AVG:
                {
                    if(iter->second.first==0){
                        char* aggVal = new char [sizeof(int)+1];
                        memset(aggVal, 0, sizeof(int)+1);
                        memcpy(aggVal+1, &iter->second.second, sizeof(int));
                        Tool::mergeTwoTuple({groupAttr}, val, len+1, {aggAttr}, aggVal, sizeof(int)+1, data);
                        delete [] aggVal;
                        delete [] val;
                        iter++;
                        return 0;
                    }
                    float avg = iter->second.second / iter->second.first;
                    char* temp = new char [sizeof(float) + 1];
                    memset(temp, 0, sizeof(float) + 1);
                    memcpy(temp+1, &avg, sizeof(float));
                    Tool:: mergeTwoTuple({groupAttr}, val, len+1, {aggAttr}, (char*)temp, sizeof(float)+1, data);
                    delete[] temp;
                    delete[] val;
                    iter++;
                    return 0;
                }
            }
        }
        delete [] val;
        return -1;
    }

    RC Aggregate::getNext(void* data){
        if (this->done) return QE_EOF;

        char* tuple = new char [PAGE_SIZE];
        char* key = new char [PAGE_SIZE];
        float floatNum = 0;
        int intNum = 0;
        std::vector<Attribute> attrs;
        iter->getAttributes(attrs);
        memset(tuple, 0, PAGE_SIZE);

        while(iter->getNextTuple(tuple) != QE_EOF){
            RID rid;
            Record record(attrs, tuple, rid);
            memset(key, 0, PAGE_SIZE);
            record.getAttribute(this->aggAttr.name, attrs, key);
            char nullIndicator = key[0];
            if(nullIndicator==-128)continue;
            this->count ++;

            memcpy(&intNum, key+1, sizeof(int));
            memcpy(&floatNum, key+1, sizeof(float));

            switch (this->op) {
                case MIN:
                    if(this->aggAttr.type==TypeInt)this->num = std::min(this->num, (float)intNum);
                    else this->num = std::min(this->num, floatNum);
                    break;
                case MAX:
                    if(this->aggAttr.type==TypeInt)this->num = std::max(this->num, (float)intNum);
                    else this->num = std::max(this->num, floatNum);
                    break;
                case AVG:
                case SUM:
                    if(this->aggAttr.type==TypeInt)this->num += intNum;
                    else this->num += floatNum;
                    break;
            }
        }

        char nullIndicator = 0;
        if(this->count==0){
            nullIndicator = -128;
        }
        memcpy(data, &nullIndicator, sizeof(char));

        switch(op){
            // Use this.num to store all intermediate result
            case MAX:
            case MIN:
            case SUM:
                if(this->aggAttr.type==TypeInt) {
                    int res = this->num;
                    memcpy((char*)data + sizeof(char), &res, sizeof(int));
                }
                else memcpy((char*)data + sizeof(char), &this->num, sizeof(float));
                break;
            case COUNT:
            {
                float res = this->count;
                memcpy((char*)data + sizeof(char), &res, sizeof(float));
                break;
            }
            case AVG:
            {
                float avg = (this->count == 0 ? 0 : this->num / this->count);
                memcpy((char*)data + sizeof(char), &avg, sizeof(float));
                break;
            }
        }

        this->done = true;
        delete [] tuple;
        delete [] key;
        return 0;
    }

    RC Aggregate::getAttributes(std::vector<Attribute> &attrs) const {
        attrs.clear();
        if(groupAttr.length!=-1){
            attrs.push_back(groupAttr);
        }
        std::string name;
        switch(this->op){
            case MIN:
                name = "MIN";
                break;
            case MAX:
                name = "MAX";
                break;
            case COUNT:
                name = "COUNT";
                break;
            case SUM:
                name = "SUM";
                break;
            case AVG:
                name = "AVG";
                break;
        }
        std::string attrName = name + "(" + this->aggAttr.name + ")";
        Attribute attr;
        attr.name = attrName;
        attr.type = this->aggAttr.type;
        if(this->op==AVG){
            attr.type = TypeReal;
        }
        attr.length = this->aggAttr.length;
        attrs.push_back(attr);
        return 0;
    }

    void Aggregate::initGroupBy() {
        char* attrData = new char [PAGE_SIZE];
        char* tuple = new char [PAGE_SIZE];
        char* val = new char [PAGE_SIZE];
        memset(tuple, 0, PAGE_SIZE);
        while(iter->getNextTuple(tuple) != QE_EOF) {
            memset(attrData, 0, PAGE_SIZE);
            RID rid;
            Record nextRecord(attributes, tuple, rid);
            nextRecord.getAttribute(groupAttr.name, attributes, attrData);
            char nullIndicator = attrData[0];
            if (nullIndicator == -128)continue;
            Key* key = new Key(attrData + 1, groupAttr.type);

            if (groupMap.find(*key) == groupMap.end()) {
                float num = (op==MIN? std::numeric_limits<float>::max() : 0);
                groupMap.insert({*key, {0, num}});
            }
            int id = 0;
            for(;id<attributes.size();id++){
                if(attributes[id].name==groupAttr.name)break;
            }
            int intNum = 0;
            float floatNum = 0;
            memset(val, 0, PAGE_SIZE);
            std::string attrName = getAggName();
            nextRecord.getAttribute(attrName, attributes, val);
            memcpy(&intNum, val+1, sizeof(int));
            memcpy(&floatNum, val+1, sizeof(int));
            nullIndicator = val[0];
            switch(op) {
                case MIN:
                    if(nullIndicator!=-128){
                        if(aggAttr.type==TypeInt)groupMap[*key].second = std::min(groupMap[*key].second, (float)intNum);
                        else groupMap[*key].second = std::min(groupMap[*key].second, floatNum);
                    }
                    break;
                case MAX:
                    if(nullIndicator!=-128){
                        if(aggAttr.type==TypeInt)groupMap[*key].second = std::max(groupMap[*key].second, (float)intNum);
                        else groupMap[*key].second = std::max(groupMap[*key].second, floatNum);
                    }
                    break;
                case COUNT:
                    if(nullIndicator!=-128){
                        groupMap[*key].first++;
                    }
                    break;
                case SUM:
                case AVG:
                    if(nullIndicator!=-128){
                        if(aggAttr.type==TypeInt)groupMap[*key].second+=intNum;
                        else groupMap[*key].second+=floatNum;
                        groupMap[*key].first++;
                    }
                    break;
            }
        }
        delete [] attrData;
        delete [] tuple;
        delete [] val;
    }

    std::string Aggregate::getAggName() {
        std::string name;
        switch(this->op){
            case MIN:
                name = "MIN";
                break;
            case MAX:
                name = "MAX";
                break;
            case COUNT:
                name = "COUNT";
                break;
            case SUM:
                name = "SUM";
                break;
            case AVG:
                name = "AVG";
                break;
        }
        return name+"("+aggAttr.name+")";
    }
} // namespace PeterDB