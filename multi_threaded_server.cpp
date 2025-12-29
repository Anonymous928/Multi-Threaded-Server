#include <iostream>
#include <thread>
#include <vector>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <fstream>
#include <sstream>
#include <cstring>
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>

// --- THREAD POOL CLASS ---
class ThreadPool {
public:
    ThreadPool(size_t numThreads);
    ~ThreadPool();
    void enqueue(int clientSocket); // Add a client to the queue

private:
    std::vector<std::thread> workers;      // The worker threads
    std::queue<int> tasks;                 // The queue of Client Sockets
    
    std::mutex queueMutex;                 // Protects the queue
    std::condition_variable condition;     // Wakes up workers
    bool stop;                             // Flag to stop the server

    void workerThread();                   // The infinite loop for workers
    void handleClient(int clientSocket);   // The actual HTTP logic
};

// Constructor: Launches the threads
ThreadPool::ThreadPool(size_t numThreads) : stop(false) {
    for(size_t i = 0; i < numThreads; ++i) {
        workers.emplace_back([this] { this->workerThread(); });
    }
}

// Destructor: Joins all threads
ThreadPool::~ThreadPool() {
    {
        std::unique_lock<std::mutex> lock(queueMutex);
        stop = true;
    }
    condition.notify_all();
    for(std::thread &worker : workers)
        worker.join();
}

// Enqueue: Main thread calls this to hand off a client
void ThreadPool::enqueue(int clientSocket) {
    {
        std::unique_lock<std::mutex> lock(queueMutex);
        tasks.push(clientSocket);
    } // Lock releases automatically here
    condition.notify_one(); // Wake up ONE worker
}

// Worker Loop: Threads sit here waiting for work
void ThreadPool::workerThread() {
    while(true) {
        int clientSocket;
        {
            std::unique_lock<std::mutex> lock(queueMutex);
            // Wait until a task appears OR we are stopping
            condition.wait(lock, [this]{ return this->stop || !this->tasks.empty(); });
            
            if(this->stop && this->tasks.empty()) return;
            
            // Get the task
            clientSocket = tasks.front();
            tasks.pop();
        } // Lock releases here. We can now process safely in parallel!

        handleClient(clientSocket);
    }
}

void ThreadPool::handleClient(int clientSocket) {
    char buffer[30000] = {0};
    read(clientSocket, buffer, 30000);

    // Prepare Response
    std::ifstream file("index.html");
    std::stringstream buffer_stream;
    if (file) {
        buffer_stream << file.rdbuf();
    } else {
        buffer_stream << "<html><body><h1>404 Not Found</h1></body></html>";
    }
    std::string html_content = buffer_stream.str();

    std::string http_response = 
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/html\r\n"
        "Content-Length: " + std::to_string(html_content.length()) + "\r\n"
        "\r\n" + html_content;

    send(clientSocket, http_response.c_str(), http_response.length(), 0);
    close(clientSocket);
}

// --- MAIN SERVER ---
int main() {
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    
    sockaddr_in address;
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;
    address.sin_port = htons(8080);
    
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    bind(server_fd, (struct sockaddr*)&address, sizeof(address));
    listen(server_fd, 10); // Backlog size 10
    
    // Create Pool with 4 Threads
    ThreadPool pool(4);
    
    std::cout << "Multi-Threaded Server listening on Port 8080..." << std::endl;

    while(true) {
        int addrlen = sizeof(address);
        int new_socket = accept(server_fd, (struct sockaddr*)&address, (socklen_t*)&addrlen);
        
        if (new_socket >= 0) {
            // Add to the queue
            pool.enqueue(new_socket);
        }
    }
    
    return 0;
}