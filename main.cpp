// main.cpp
#include <bits/stdc++.h>
using namespace std;

/*
  Simplified B+ Tree (order defined by MAX_KEYS) for Employee records.
  - Key: string (Employee ID) -> allows prefix-based search
  - Leaf nodes store (key, Employee) pairs and are linked via `next` for fast range scans.
  - Internal nodes store keys as separators and child pointers.
  - Supports: insert, search (exact), remove, prefixSearch(prefix)
  - Added: sends insert/delete events to Flask server via curl JSON POST:
      POST http://127.0.0.1:5000/api/add   -> JSON {id,name,department,age}
      POST http://127.0.0.1:5000/api/delete -> JSON {id}
*/

struct Employee {
    string id;       // Key used in B+Tree
    string name;
    string department;
    int age{};
};

static const int MAX_KEYS = 4; // small for demo; in practice choose larger (e.g., 64/128)

// Forward decl
struct Node;

struct Node {
    bool isLeaf;
    vector<string> keys;
    vector<Node*> children;      // internal: size = keys+1
    vector<Employee> values;     // leaf: aligned with keys
    Node* parent = nullptr;
    Node* next = nullptr;        // leaf-level linked list

    Node(bool leaf=false): isLeaf(leaf) {}
};

class BPlusTree {
    Node* root = nullptr;

public:
    ~BPlusTree(){ freeAll(root); }

    void insert(const Employee& emp) {
        if (!root) {
            root = new Node(true);
            root->keys.push_back(emp.id);
            root->values.push_back(emp);
            return;
        }
        Node* leaf = findLeaf(emp.id);
        // Insert or replace if same key
        auto it = lower_bound(leaf->keys.begin(), leaf->keys.end(), emp.id);
        int pos = int(it - leaf->keys.begin());
        if (pos < (int)leaf->keys.size() && leaf->keys[pos] == emp.id) {
            leaf->values[pos] = emp; // replace
        } else {
            leaf->keys.insert(leaf->keys.begin()+pos, emp.id);
            leaf->values.insert(leaf->values.begin()+pos, emp);
            if ((int)leaf->keys.size() > MAX_KEYS) splitLeaf(leaf);
        }
    }

    bool search(const string& id, Employee& out) const {
        Node* leaf = findLeafConst(id);
        if (!leaf) return false;
        auto it = lower_bound(leaf->keys.begin(), leaf->keys.end(), id);
        int pos = int(it - leaf->keys.begin());
        if (pos < (int)leaf->keys.size() && leaf->keys[pos] == id) {
            out = leaf->values[pos];
            return true;
        }
        return false;
    }

    // Collect all employees with ID starting with prefix
    vector<Employee> prefixSearch(const string& prefix) const {
        vector<Employee> res;
        if (!root) return res;
        // find first key >= prefix
        Node* leaf = leftmostLeafForPrefix(prefix);
        if (!leaf) return res;
        string limit = prefixUpperBound(prefix);
        // Iterate leaves until keys >= limit
        while (leaf) {
            for (size_t i=0;i<leaf->keys.size();++i) {
                const string& k = leaf->keys[i];
                if (k >= limit) return res;
                if (k.rfind(prefix, 0) == 0) { // starts_with
                    res.push_back(leaf->values[i]);
                } else if (k > prefix && !startsWithSamePrefix(prefix, k)) {
                    // Optimization: once we pass the prefix band, stop
                    return res;
                }
            }
            leaf = leaf->next;
        }
        return res;
    }

    bool remove(const string& id) {
        if (!root) return false;
        Node* leaf = findLeaf(id);
        if (!leaf) return false;
        auto it = lower_bound(leaf->keys.begin(), leaf->keys.end(), id);
        int pos = int(it - leaf->keys.begin());
        if (pos == (int)leaf->keys.size() || leaf->keys[pos] != id) return false;

        leaf->keys.erase(leaf->keys.begin()+pos);
        leaf->values.erase(leaf->values.begin()+pos);

        // If root leaf becomes empty
        if (leaf == root && leaf->keys.empty()) {
            delete root;
            root = nullptr;
            return true;
        }

        // Rebalance if underflow
        if (underflows(leaf)) rebalance(leaf);
        return true;
    }

    // For quick demo/testing
    void printTree() const {
        if (!root) { cout << "[empty]\n"; return; }
        // Level-order
        queue<Node*> q; q.push(root);
        int level = 0;
        cout << "B+ Tree (max keys="<<MAX_KEYS<<")\n";
        while(!q.empty()){
            int sz = (int)q.size();
            cout << "Level "<<level++<<": ";
            while(sz--){
                Node* n = q.front(); q.pop();
                cout << (n->isLeaf? "[L ":"[I ");
                for (size_t i=0;i<n->keys.size();++i){
                    cout << n->keys[i];
                    if (i+1<n->keys.size()) cout << " | ";
                }
                cout << "]  ";
                if (!n->isLeaf) {
                    for (auto* c: n->children) q.push(c);
                }
            }
            cout << "\n";
        }
        // Print leaf chain
        Node* lf = leftmostLeaf(root);
        cout << "Leaves: ";
        while(lf){
            cout << "{";
            for (size_t i=0;i<lf->keys.size();++i){
                cout << lf->keys[i];
                if (i+1<lf->keys.size()) cout << ",";
            }
            cout << "}";
            lf = lf->next;
            if (lf) cout << " -> ";
        }
        cout << "\n";
    }

private:
    // Utils
    static bool startsWithSamePrefix(const string& prefix, const string& s){
        if (s.size() < prefix.size()) return false;
        for (size_t i=0;i<prefix.size();++i) if (s[i]!=prefix[i]) return false;
        return true;
    }

    // Next lexicographic string after all strings with given prefix (simple method)
    static string prefixUpperBound(const string& prefix){
        string lim = prefix;
        lim.push_back(char(127)); // DEL, larger than typical ASCII
        return lim;
    }

    Node* findLeaf(const string& key) const {
        Node* cur = root;
        if (!cur) return nullptr;
        while (cur && !cur->isLeaf){
            int idx = int(upper_bound(cur->keys.begin(), cur->keys.end(), key) - cur->keys.begin());
            cur = cur->children[idx];
        }
        return cur;
    }

    Node* findLeafConst(const string& key) const { return findLeaf(key); }

    Node* leftmostLeafForPrefix(const string& prefix) const {
        if (!root) return nullptr;
        Node* cur = root;
        while (cur && !cur->isLeaf){
            int idx = int(lower_bound(cur->keys.begin(), cur->keys.end(), prefix) - cur->keys.begin());
            cur = cur->children[idx];
        }
        // We return this leaf; forward scan via leaf->next will cover all >= prefix.
        return cur;
    }

    Node* leftmostLeaf(Node* n) const {
        if (!n) return nullptr;
        while (!n->isLeaf) n = n->children.front();
        return n;
    }

    bool underflows(Node* n) const {
        if (n == root) return false;
        int minKeys = (MAX_KEYS + 1)/2; // ceil(MAX_KEYS/2)
        if (n->isLeaf) return (int)n->keys.size() < minKeys;
        // internal: min keys = ceil(MAX_KEYS/2) - 1 (typical for B+ internal nodes)
        int minInternal = ((MAX_KEYS + 1)/2) - 1;
        return (int)n->keys.size() < max(1, minInternal);
    }

    void splitLeaf(Node* leaf){
        int mid = (int)leaf->keys.size()/2;
        Node* newLeaf = new Node(true);
        newLeaf->parent = leaf->parent;

        // move second half to newLeaf
        newLeaf->keys.assign(leaf->keys.begin()+mid, leaf->keys.end());
        newLeaf->values.assign(leaf->values.begin()+mid, leaf->values.end());
        leaf->keys.resize(mid);
        leaf->values.resize(mid);

        // link leaf chain
        newLeaf->next = leaf->next;
        leaf->next = newLeaf;

        string upKey = newLeaf->keys.front();
        insertIntoParent(leaf, upKey, newLeaf);
    }

    void splitInternal(Node* n){
        // n has > MAX_KEYS keys
        int midIdx = (int)n->keys.size()/2;
        string upKey = n->keys[midIdx];

        Node* right = new Node(false);
        right->parent = n->parent;

        // keys to right: after mid key
        right->keys.assign(n->keys.begin()+midIdx+1, n->keys.end());
        n->keys.resize(midIdx);

        // children split: left keeps first midIdx+1 children, right gets rest
        right->children.assign(n->children.begin()+midIdx+1, n->children.end());
        n->children.resize(midIdx+1);
        for (auto* c: right->children) c->parent = right;

        insertIntoParent(n, upKey, right);
    }

    void insertIntoParent(Node* left, const string& key, Node* right){
        if (left == root && left->parent == nullptr){
            // create new root
            Node* newRoot = new Node(false);
            newRoot->keys = {key};
            newRoot->children = {left, right};
            left->parent = right->parent = newRoot;
            root = newRoot;
            return;
        }
        Node* p = left->parent;
        // find position to insert key and right pointer after left
        int pos = 0;
        while (pos < (int)p->children.size() && p->children[pos] != left) pos++;
        // insert key at pos, child (right) at pos+1
        p->keys.insert(p->keys.begin()+pos, key);
        p->children.insert(p->children.begin()+pos+1, right);
        right->parent = p;

        if ((int)p->keys.size() > MAX_KEYS) splitInternal(p);
    }

    void rebalance(Node* n){
        if (n == root) {
            // If root internal with no keys, collapse
            if (!n->isLeaf && n->keys.empty()){
                Node* newRoot = n->children.empty() ? nullptr : n->children[0];
                if (newRoot) newRoot->parent = nullptr;
                delete n;
                root = newRoot;
            }
            return;
        }
        Node* p = n->parent;
        // find index of n in parent
        int idx = 0; while (idx < (int)p->children.size() && p->children[idx] != n) idx++;

        Node* leftSibling = (idx>0) ? p->children[idx-1] : nullptr;
        Node* rightSibling = (idx+1<(int)p->children.size()) ? p->children[idx+1] : nullptr;

        // Try borrow from left
        if (leftSibling && canBorrow(leftSibling, n->isLeaf)){
            borrowFromLeft(p, idx, n, leftSibling);
            return;
        }
        // Try borrow from right
        if (rightSibling && canBorrow(rightSibling, n->isLeaf)){
            borrowFromRight(p, idx, n, rightSibling);
            return;
        }
        // Merge with sibling
        if (leftSibling) {
            mergeNodes(p, idx-1, leftSibling, n);
        } else if (rightSibling) {
            mergeNodes(p, idx, n, rightSibling);
        }

        // If parent underflows, continue up
        if (p != root && underflows(p)) rebalance(p);
        else if (p == root && !p->isLeaf && p->keys.empty()){
            // collapse root
            Node* newRoot = p->children[0];
            newRoot->parent = nullptr;
            delete p;
            root = newRoot;
        }
    }

    bool canBorrow(Node* sib, bool leaf) const {
        int minKeysLeaf = (MAX_KEYS + 1)/2;
        int minInternal = ((MAX_KEYS + 1)/2) - 1;
        if (leaf) return (int)sib->keys.size() > minKeysLeaf;
        return (int)sib->keys.size() > max(1, minInternal);
    }

    void borrowFromLeft(Node* parent, int idx, Node* n, Node* left){
        if (n->isLeaf){
            // Move last key/value from left to front of n
            n->keys.insert(n->keys.begin(), left->keys.back());
            n->values.insert(n->values.begin(), left->values.back());
            left->keys.pop_back();
            left->values.pop_back();
            // Update separator in parent
            parent->keys[idx-1] = n->keys.front();
        } else {
            // Internal: bring down parent key, move left's last child
            n->keys.insert(n->keys.begin(), parent->keys[idx-1]);
            Node* child = left->children.back();
            left->children.pop_back();
            n->children.insert(n->children.begin(), child);
            child->parent = n;

            parent->keys[idx-1] = left->keys.back();
            left->keys.pop_back();
        }
    }

    void borrowFromRight(Node* parent, int idx, Node* n, Node* right){
        if (n->isLeaf){
            // Move first key/value from right to end of n
            n->keys.push_back(right->keys.front());
            n->values.push_back(right->values.front());
            right->keys.erase(right->keys.begin());
            right->values.erase(right->values.begin());
            // Update separator
            parent->keys[idx] = right->keys.front();
        } else {
            // Internal
            n->keys.push_back(parent->keys[idx]);
            Node* child = right->children.front();
            right->children.erase(right->children.begin());
            n->children.push_back(child);
            child->parent = n;

            parent->keys[idx] = right->keys.front();
            right->keys.erase(right->keys.begin());
        }
    }

    void mergeNodes(Node* parent, int sepIdx, Node* left, Node* right){
        if (left->isLeaf){
            // Concatenate right into left
            left->keys.insert(left->keys.end(), right->keys.begin(), right->keys.end());
            left->values.insert(left->values.end(), right->values.begin(), right->values.end());
            left->next = right->next;

            // Remove separator key and right child
            parent->keys.erase(parent->keys.begin()+sepIdx);
            parent->children.erase(parent->children.begin()+sepIdx+1);
            delete right;
        } else {
            // Bring down separator
            left->keys.push_back(parent->keys[sepIdx]);
            // Move keys/children
            left->keys.insert(left->keys.end(), right->keys.begin(), right->keys.end());
            left->children.insert(left->children.end(), right->children.begin(), right->children.end());
            for (auto* c: right->children) c->parent = left;

            parent->keys.erase(parent->keys.begin()+sepIdx);
            parent->children.erase(parent->children.begin()+sepIdx+1);
            delete right;
        }
    }

    void freeAll(Node* n){
        if (!n) return;
        if (!n->isLeaf){
            for (auto* c: n->children) freeAll(c);
        }
        delete n;
    }
};

// ------------------ Demo CLI ------------------

// Helper: escape JSON string for shell (very simple)
static string shell_escape(const string &s){
    // wrap in single quotes, but single quotes inside need special handling
    string out = "'";
    for (char c: s){
        if (c == '\'') out += "'\\''"; // close, escaped, reopen
        else out.push_back(c);
    }
    out.push_back('\'');
    return out;
}

// Send insert/update to Flask via curl (JSON POST)
// Requires: curl available in PATH and Flask server running at 127.0.0.1:5000
static void sendToServer(const Employee &e){
    // basic check
    string url = "http://127.0.0.1:5000/api/add";
    // Build JSON (minimal escaping)
    ostringstream js;
    js << "{\"id\":\"";
    for (char c: e.id) if (c=='"') js << "\\\""; else js<<c;
    js << "\",\"name\":\"";
    for (char c: e.name) if (c=='"') js << "\\\""; else js<<c;
    js << "\",\"department\":\"";
    for (char c: e.department) if (c=='"') js << "\\\""; else js<<c;
    js << "\",\"age\":" << e.age << "}";
    string json = js.str();

    // Compose curl command. -s for silent, -S to show errors, --max-time 5
    ostringstream cmd;
    cmd << "curl -s -S -X POST -H \"Content-Type: application/json\" -d " << shell_escape(json)
        << " " << shell_escape(url) << " --max-time 5";
    int rc = system(cmd.str().c_str());
    if (rc != 0){
        cout << "[Warning] failed to send to server (curl rc="<<rc<<"). Is Flask running?\n";
    }
}

// Send delete to Flask via curl (JSON POST)
static void sendDeleteToServer(const string &id){
    string url = "http://127.0.0.1:5000/api/delete";
    ostringstream js;
    js << "{\"id\":\"";
    for (char c: id) if (c=='"') js << "\\\""; else js<<c;
    js << "\"}";
    string json = js.str();

    ostringstream cmd;
    cmd << "curl -s -S -X POST -H \"Content-Type: application/json\" -d " << shell_escape(json)
        << " " << shell_escape(url) << " --max-time 5";
    int rc = system(cmd.str().c_str());
    if (rc != 0){
        cout << "[Warning] failed to send delete to server (curl rc="<<rc<<"). Is Flask running?\n";
    }
}

void printEmployee(const Employee& e){
    cout << "ID: " << e.id << ", Name: " << e.name
         << ", Dept: " << e.department << ", Age: " << e.age << "\n";
}

int main(){
    ios::sync_with_stdio(false);
    cin.tie(nullptr);
    cout.setf(std::ios::unitbuf); // auto-flush cout so prompts always appear

    auto trim = [](string &s){
        auto notspace = [](int ch){ return !std::isspace(ch); };
        s.erase(s.begin(), std::find_if(s.begin(), s.end(), notspace));
        s.erase(std::find_if(s.rbegin(), s.rend(), notspace).base(), s.end());
    };

    BPlusTree tree;
    while (true){
        cout << "\n--- B+ Tree Employee DB ---\n";
        cout << "1) Insert employee\n";
        cout << "2) Search by ID\n";
        cout << "3) Delete by ID\n";
        cout << "4) Prefix search by ID\n";
        cout << "5) Print tree (debug)\n";
        cout << "0) Exit\n";
        cout << "Choose: " << flush;

        string line;
        if (!getline(cin, line)) break; // EOF or stream closed
        trim(line);
        if (line.empty()) continue;

        int ch = -1;
        try { ch = stoi(line); } catch(...) { cout << "Invalid choice.\n"; continue; }

        if (ch==0) break;

        if (ch==1){
            Employee e;

            cout << "Enter ID (string): ";
            if (!getline(cin, e.id)) break;
            trim(e.id);
            if (e.id.empty()){ cout << "ID cannot be empty.\n"; continue; }

            cout << "Enter Name: ";
            if (!getline(cin, e.name)) break;
            trim(e.name);

            cout << "Enter Department: ";
            if (!getline(cin, e.department)) break;
            trim(e.department);

            cout << "Enter Age: ";
            string ages; if (!getline(cin, ages)) break;
            trim(ages);
            try { e.age = stoi(ages); } catch(...) { cout << "Invalid age.\n"; continue; }

            tree.insert(e);
            cout << "Inserted/Updated.\n";

            // send to flask server to save in MySQL
            sendToServer(e);

        } else if (ch==2){
            cout << "Enter ID: ";
            string id; if (!getline(cin, id)) break; trim(id);
            Employee out;
            if (tree.search(id, out)) printEmployee(out);
            else cout << "Not found.\n";

        } else if (ch==3){
            cout << "Enter ID: ";
            string id; if (!getline(cin, id)) break; trim(id);
            bool ok = tree.remove(id);
            cout << (ok? "Deleted.\n":"Key not found.\n");
            if (ok){
                sendDeleteToServer(id);
            }

        } else if (ch==4){
            cout << "Enter ID prefix: ";
            string p; if (!getline(cin, p)) break; trim(p);
            auto v = tree.prefixSearch(p);
            if (v.empty()) cout << "No matches.\n";
            else {
                cout << "Matches ("<<v.size()<<"):\n";
                for (auto& e: v) printEmployee(e);
            }

        } else if (ch==5){
            tree.printTree();

        } else {
            cout << "Invalid choice.\n";
        }
    }

    cout << "Goodbye.\n";
    return 0;
}
