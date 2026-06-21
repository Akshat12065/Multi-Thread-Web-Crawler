// Mini Multithreaded Web Crawler
//
// A breadth-first, multithreaded web crawler built with a fixed-size
// thread pool, a thread-safe blocking queue, and libcurl for HTTP.
//
// Concurrency techniques demonstrated:
//   - producer/consumer thread pool (std::thread)
//   - thread-safe blocking queue (std::mutex + std::condition_variable)
//   - shared-state protection for the "visited URLs" set (std::mutex)
//   - lock-free termination detection via std::atomic<int> "in-flight" counter
//
// Usage:
//   mini_crawler <start-url> [maxDepth=1] [threads=4]

#include "ThreadSafeQueue.h"

#include <atomic>
#include <curl/curl.h>
#include <iostream>
#include <mutex>
#include <regex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

namespace {

struct Task {
    std::string url;
    int depth;
};

// libcurl write callback: appends received bytes to a std::string.
size_t writeCallback(char* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* out = static_cast<std::string*>(userdata);
    out->append(ptr, size * nmemb);
    return size * nmemb;
}

// Fetches a URL's body. Returns "" on any failure (network error,
// non-2xx response, timeout, etc.) so callers can just skip it.
std::string fetch(const std::string& url) {
    CURL* curl = curl_easy_init();
    if (!curl) return "";

    std::string body;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "mini-crawler/1.0");

    long httpCode = 0;
    CURLcode res = curl_easy_perform(curl);
    if (res == CURLE_OK) {
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
    }
    curl_easy_cleanup(curl);

    if (res != CURLE_OK || httpCode < 200 || httpCode >= 300) return "";
    return body;
}

// Extracts every href target from raw HTML. Handles absolute
// (http/https) links and root-relative ("/path") links; anything else
// (mailto:, javascript:, fragment-only, page-relative paths) is
// skipped to keep the resolver simple.
std::vector<std::string> extractLinks(const std::string& html, const std::string& baseUrl) {
    std::vector<std::string> links;
    static const std::regex hrefRegex(R"(href\s*=\s*["']([^"'#]+)["'])", std::regex::icase);

    for (auto it = std::sregex_iterator(html.begin(), html.end(), hrefRegex);
         it != std::sregex_iterator(); ++it) {
        std::string link = (*it)[1].str();

        if (link.rfind("http://", 0) == 0 || link.rfind("https://", 0) == 0) {
            links.push_back(link);
        } else if (!link.empty() && link[0] == '/') {
            auto schemeEnd = baseUrl.find("://");
            if (schemeEnd != std::string::npos) {
                auto hostEnd = baseUrl.find('/', schemeEnd + 3);
                std::string origin = (hostEnd == std::string::npos) ? baseUrl : baseUrl.substr(0, hostEnd);
                links.push_back(origin + link);
            }
        }
    }
    return links;
}

class Crawler {
public:
    Crawler(int maxDepth, int numThreads) : maxDepth_(maxDepth) {
        for (int i = 0; i < numThreads; ++i) {
            workers_.emplace_back([this] { workerLoop(); });
        }
    }

    void start(const std::string& seedUrl) { enqueue({seedUrl, 0}); }

    void join() {
        for (auto& t : workers_) t.join();
    }

private:
    // Adds a task to the queue if its URL hasn't been seen before.
    // Increments the in-flight counter BEFORE pushing, so the count
    // never hits zero while there's still work about to be queued.
    void enqueue(Task task) {
        {
            std::lock_guard<std::mutex> lock(visitedMtx_);
            if (!visited_.insert(task.url).second) return;  // already seen
        }
        inFlight_.fetch_add(1, std::memory_order_relaxed);
        queue_.push(std::move(task));
    }

    void workerLoop() {
        while (auto taskOpt = queue_.pop()) {
            Task task = *taskOpt;
            {
                std::lock_guard<std::mutex> lock(coutMtx_);
                std::cout << "[depth " << task.depth << "] " << task.url << "\n";
            }

            if (task.depth < maxDepth_) {
                std::string body = fetch(task.url);
                if (!body.empty()) {
                    for (auto& link : extractLinks(body, task.url)) {
                        enqueue({link, task.depth + 1});
                    }
                }
            }

            // We're done with this task. If we were the last one
            // in-flight, no thread can ever enqueue more work, so
            // it's safe to wake everyone and let them exit.
            if (inFlight_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                queue_.stop();
            }
        }
    }

    int maxDepth_;
    std::atomic<int> inFlight_{0};
    ThreadSafeQueue<Task> queue_;
    std::unordered_set<std::string> visited_;
    std::mutex visitedMtx_;
    std::mutex coutMtx_;
    std::vector<std::thread> workers_;
};

}  // namespace

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <start-url> [maxDepth=1] [threads=4]\n";
        return 1;
    }

    std::string startUrl = argv[1];
    int maxDepth = argc >= 3 ? std::stoi(argv[2]) : 1;
    int numThreads = argc >= 4 ? std::stoi(argv[3]) : 4;

    curl_global_init(CURL_GLOBAL_DEFAULT);
    {
        Crawler crawler(maxDepth, numThreads);
        crawler.start(startUrl);
        crawler.join();
    }
    curl_global_cleanup();

    std::cout << "Crawl complete.\n";
    return 0;
}
