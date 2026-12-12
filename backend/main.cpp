
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/asio.hpp>
#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>
#include <ctime>

namespace beast = boost::beast;
namespace http = beast::http;
namespace net = boost::asio;

using tcp = net::ip::tcp;
using json = nlohmann::json;
using namespace std;

static const string DB_URL =
    "https://grocery-store-255d7-default-rtdb.firebaseio.com";

size_t WriteCallback(void* contents, size_t size,
                     size_t nmemb, string* output) {
    output->append(static_cast<char*>(contents), size * nmemb);
    return size * nmemb;
}

struct FirebaseResult {
    long status = 0;
    string body;
    string error;
};

FirebaseResult firebaseRequest(
    const string& method,
    const string& path,
    const string& body,
    const string& token
) {
    FirebaseResult result;
    CURL* curl = curl_easy_init();

    if (!curl) {
        result.error = "Could not initialize Firebase connection.";
        return result;
    }

    string url = DB_URL + path + ".json";

    if (!token.empty()) {
        url += "?auth=" + token;
    }

    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(
        headers, "Content-Type: application/json"
    );

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &result.body);
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method.c_str());
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 20L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);

    if (method == "PUT" || method == "POST" ||
        method == "PATCH") {
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE,
                         static_cast<long>(body.size()));
    }

    CURLcode code = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE,
                      &result.status);

    if (code != CURLE_OK) {
        result.error = curl_easy_strerror(code);
    }

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    return result;
}

string bearerToken(
    const http::request<http::string_body>& req
) {
    auto it = req.find(http::field::authorization);

    if (it == req.end()) return "";

    string value(it->value());
    const string prefix = "Bearer ";

    if (value.rfind(prefix, 0) != 0) return "";

    return value.substr(prefix.size());
}

json errorJson(const string& message) {
    return json{{"error", message}};
}

http::response<http::string_body> makeResponse(
    http::status status,
    const json& payload,
    unsigned version,
    bool keepAlive = false
) {
    http::response<http::string_body> res{status, version};

    res.set(http::field::server, "GroceryCppBackend");
    res.set(http::field::content_type,
            "application/json; charset=utf-8");
    res.set(http::field::access_control_allow_origin, "*");
    res.set(http::field::access_control_allow_headers,
            "Authorization, Content-Type");
    res.set(http::field::access_control_allow_methods,
            "GET, POST, OPTIONS");

    res.keep_alive(keepAlive);
    res.body() = payload.dump();
    res.prepare_payload();

    return res;
}

http::response<http::string_body> handleRequest(
    const http::request<http::string_body>& req
) {
    const unsigned version = req.version();
    const string target(req.target());

    cout << "REQUEST RECEIVED: "
         << req.method_string() << " "
         << target << endl;

    // CORS PREFLIGHT
    if (req.method() == http::verb::options) {
        return makeResponse(
            http::status::ok,
            json::object(),
            version,
            req.keep_alive()
        );
    }

    // PUBLIC HEALTH CHECK - NO FIREBASE LOGIN REQUIRED
    if (req.method() == http::verb::get &&
        target == "/health") {

        return makeResponse(
            http::status::ok,
            json{
                {"status", "ok"},
                {"service", "grocery-cpp-backend"},
                {"build", "66af389-health-fix"}
            },
            version,
            req.keep_alive()
        );
    }

    // FIREBASE AUTHENTICATION
    string token = bearerToken(req);

    if (token.empty()) {
        return makeResponse(
            http::status::unauthorized,
            errorJson(
                "Firebase login required. Sign in on the website first."
            ),
            version,
            req.keep_alive()
        );
    }

    // GET PRODUCTS
    if (req.method() == http::verb::get &&
        target == "/api/products") {

        auto result = firebaseRequest(
            "GET", "/products", "", token
        );

        if (result.status < 200 ||
            result.status >= 300 ||
            result.body.empty()) {

            return makeResponse(
                http::status::bad_gateway,
                errorJson(
                    result.error.empty()
                    ? result.body : result.error
                ),
                version,
                req.keep_alive()
            );
        }

        json products = json::parse(
            result.body, nullptr, false
        );

        if (products.is_discarded() || products.is_null()) {
            products = json::object();

            const vector<string> names = {
                "Rice", "Sugar", "Milk", "Oil", "Wheat",
                "Dal", "Salt", "Tea", "Soap"
            };

            const int prices[] = {
                60, 45, 30, 120, 40, 100, 20, 150, 35
            };

            const int stocks[] = {
                100, 50, 80, 40, 100, 60, 70, 30, 50
            };

            for (int i = 0; i < 9; ++i) {
                products[to_string(i + 1)] = {
                    {"name", names[i]},
                    {"price", prices[i]},
                    {"stock", stocks[i]}
                };
            }

            auto saved = firebaseRequest(
                "PUT", "/products",
                products.dump(), token
            );

            if (saved.status < 200 ||
                saved.status >= 300) {

                return makeResponse(
                    http::status::bad_gateway,
                    errorJson(
                        "Could not initialize products: " +
                        saved.body
                    ),
                    version,
                    req.keep_alive()
                );
            }
        }

        // Original Firebase data, including imageUrl, is returned.
        return makeResponse(
            http::status::ok,
            products,
            version,
            req.keep_alive()
        );
    }

    // GET BILLS
    if (req.method() == http::verb::get &&
        target == "/api/bills") {

        auto result = firebaseRequest(
            "GET", "/bills", "", token
        );

        if (result.status < 200 ||
            result.status >= 300) {

            return makeResponse(
                http::status::bad_gateway,
                errorJson(
                    result.error.empty()
                    ? result.body : result.error
                ),
                version,
                req.keep_alive()
            );
        }

        json bills = json::parse(
            result.body, nullptr, false
        );

        if (bills.is_discarded() || bills.is_null()) {
            bills = json::object();
        }

        return makeResponse(
            http::status::ok,
            bills,
            version,
            req.keep_alive()
        );
    }

    // CHECKOUT
    if (req.method() == http::verb::post &&
        target == "/api/checkout") {

        json input = json::parse(
            req.body(), nullptr, false
        );

        if (input.is_discarded() ||
            !input.is_object()) {

            return makeResponse(
                http::status::bad_request,
                errorJson("Invalid JSON request."),
                version,
                req.keep_alive()
            );
        }

        string customerName =
            input.value("customerName", "");

        if (customerName.empty() ||
            !input.contains("items") ||
            !input["items"].is_object()) {

            return makeResponse(
                http::status::bad_request,
                errorJson(
                    "Customer name and cart items are required."
                ),
                version,
                req.keep_alive()
            );
        }

        auto loaded = firebaseRequest(
            "GET", "/products", "", token
        );

        if (loaded.status < 200 ||
            loaded.status >= 300) {

            return makeResponse(
                http::status::bad_gateway,
                errorJson(
                    "Could not load inventory: " +
                    loaded.body
                ),
                version,
                req.keep_alive()
            );
        }

        json products = json::parse(
            loaded.body, nullptr, false
        );

        if (products.is_discarded() ||
            !products.is_object()) {

            return makeResponse(
                http::status::bad_gateway,
                errorJson("Product inventory is missing or invalid."),
                version,
                req.keep_alive()
            );
        }

        json billItems = json::object();
        vector<pair<string, int>> ordered;

        double subtotal = 0.0;
        int totalItems = 0;

        for (auto it = input["items"].begin();
             it != input["items"].end(); ++it) {

            string id = it.key();
            int quantity = 0;

            try {
                quantity = it.value().get<int>();
            }
            catch (...) {
                return makeResponse(
                    http::status::bad_request,
                    errorJson("Invalid item quantity."),
                    version,
                    req.keep_alive()
                );
            }

            if (quantity <= 0 ||
                !products.contains(id) ||
                !products[id].is_object()) {

                return makeResponse(
                    http::status::bad_request,
                    errorJson("Invalid product or quantity."),
                    version,
                    req.keep_alive()
                );
            }

            int stock = products[id].value("stock", 0);
            int price = products[id].value("price", 0);

            string name = products[id].value(
                "name", "Product " + id
            );

            if (quantity > stock) {
                return makeResponse(
                    http::status::conflict,
                    errorJson(
                        "Insufficient stock for " + name +
                        ". Available: " + to_string(stock)
                    ),
                    version,
                    req.keep_alive()
                );
            }

            billItems[id] = {
                {"name", name},
                {"quantity", quantity},
                {"price", price}
            };

            ordered.push_back({id, quantity});

            subtotal +=
                static_cast<double>(quantity) * price;

            totalItems += quantity;
        }

        if (ordered.empty()) {
            return makeResponse(
                http::status::bad_request,
                errorJson("Cart is empty."),
                version,
                req.keep_alive()
            );
        }

        // TAX CALCULATION
        const double gstRate = 5.0;
        const double cstRate = 0.0;

        const double gstAmount =
            subtotal * gstRate / 100.0;

        const double cstAmount =
            subtotal * cstRate / 100.0;

        const double finalAmount =
            subtotal + gstAmount + cstAmount;

        // UPDATE STOCK
        vector<pair<string, int>> stockChanged;

        for (const auto& item : ordered) {
            string id = item.first;
            int qty = item.second;

            int newStock =
                products[id].value("stock", 0) - qty;

            json patch = {
                {"stock", newStock}
            };

            auto updated = firebaseRequest(
                "PATCH",
                "/products/" + id,
                patch.dump(),
                token
            );

            if (updated.status < 200 ||
                updated.status >= 300) {

                // ROLLBACK
                for (auto rit = stockChanged.rbegin();
                     rit != stockChanged.rend(); ++rit) {

                    int restore =
                        products[rit->first].value("stock", 0);

                    firebaseRequest(
                        "PATCH",
                        "/products/" + rit->first,
                        json{{"stock", restore}}.dump(),
                        token
                    );
                }

                return makeResponse(
                    http::status::bad_gateway,
                    errorJson(
                        "Stock update failed: " +
                        updated.body
                    ),
                    version,
                    req.keep_alive()
                );
            }

            stockChanged.push_back(item);
        }

        // SAVE BILL
        json bill = {
            {"customerName", customerName},
            {"items", billItems},
            {"totalItems", totalItems},
            {"subtotal", subtotal},
            {"gstRate", gstRate},
            {"gstAmount", gstAmount},
            {"cstRate", cstRate},
            {"cstAmount", cstAmount},
            {"finalAmount", finalAmount},
            {"timestamp",
             static_cast<long long>(time(nullptr))}
        };

        auto saved = firebaseRequest(
            "POST",
            "/bills",
            bill.dump(),
            token
        );

        if (saved.status < 200 ||
            saved.status >= 300) {

            // ROLLBACK STOCK
            for (auto rit = stockChanged.rbegin();
                 rit != stockChanged.rend(); ++rit) {

                int restore =
                    products[rit->first].value("stock", 0);

                firebaseRequest(
                    "PATCH",
                    "/products/" + rit->first,
                    json{{"stock", restore}}.dump(),
                    token
                );
            }

            return makeResponse(
                http::status::bad_gateway,
                errorJson(
                    "Bill save failed; stock rollback was attempted: " +
                    saved.body
                ),
                version,
                req.keep_alive()
            );
        }

        json billId = json::parse(
            saved.body, nullptr, false
        );

        json response = {
            {"message", "Bill saved successfully."},
            {"bill", bill},
            {"billId", billId}
        };

        return makeResponse(
            http::status::ok,
            response,
            version,
            req.keep_alive()
        );
    }

    // UNKNOWN ROUTE
    return makeResponse(
        http::status::not_found,
        errorJson("Route not found."),
        version,
        req.keep_alive()
    );
}

int main() {
    curl_global_init(CURL_GLOBAL_DEFAULT);

    try {
        const char* portEnv = getenv("PORT");

        unsigned short port =
            static_cast<unsigned short>(
                portEnv ? stoi(portEnv) : 8080
            );

        net::io_context ioc{1};

        tcp::acceptor acceptor{
            ioc,
            {net::ip::make_address("0.0.0.0"), port}
        };

        cout << "C++ Grocery API listening on port "
             << port << endl;

        for (;;) {
            tcp::socket socket{ioc};

            acceptor.accept(socket);

            beast::flat_buffer buffer;
            beast::error_code ec;

            while (!ec) {
                http::request<http::string_body> req;

                http::read(socket, buffer, req, ec);

                if (ec == http::error::end_of_stream) {
                    break;
                }

                if (ec) {
                    break;
                }

                auto res = handleRequest(req);
                bool keepAlive = res.keep_alive();

                http::write(socket, res, ec);

                if (ec || !keepAlive) {
                    break;
                }
            }

            beast::error_code shutdownEc;

            socket.shutdown(
                tcp::socket::shutdown_send,
                shutdownEc
            );
        }
    }
    catch (const exception& e) {
        cerr << "Fatal server error: "
             << e.what() << endl;

        curl_global_cleanup();
        return 1;
    }

    curl_global_cleanup();
    return 0;
}
