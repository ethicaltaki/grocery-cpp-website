        if (saved.status < 200 || saved.status >= 300) {
            for (auto rit = stockChanged.rbegin(); rit != stockChanged.rend(); ++rit) {
                int restore = products[rit->first].value("stock", 0);
                firestoreRequest(
                    "PATCH",
                    "/products/" + rit->first + "?updateMask.fieldPaths=stock",
                    toFirestoreDocument(json{{"stock", restore}}).dump(),
                    token
                );
            }

            return makeResponse(http::status::bad_gateway,
                errorJson("Bill save failed; stock rollback was attempted: " + saved.body),
                version, req.keep_alive());
        }

        json savedDoc = json::parse(saved.body, nullptr, false);
        string billId = "";
        if (!savedDoc.is_discarded() && savedDoc.contains("name")) {
            billId = documentIdFromName(savedDoc["name"].get<string>());
        }

        return makeResponse(http::status::ok,
            json{
                {"message", "Bill saved successfully."},
                {"bill", bill},
                {"billId", billId}
            },
            version, req.keep_alive());
    }

    return makeResponse(http::status::not_found,
        errorJson("Route not found."), version, req.keep_alive());
}

int main() {
    curl_global_init(CURL_GLOBAL_DEFAULT);

    try {
        const char* portEnv = std::getenv("PORT");
        unsigned short port = static_cast<unsigned short>(
            portEnv ? std::stoi(portEnv) : 8080
        );

        net::io_context ioc{1};
        tcp::acceptor acceptor{
            ioc, {net::ip::make_address("0.0.0.0"), port}
        };

        cout << "C++ Grocery API (Firestore) listening on port "
             << port << endl;

        for (;;) {
            tcp::socket socket{ioc};
            acceptor.accept(socket);

            beast::flat_buffer buffer;
            beast::error_code ec;

            while (!ec) {
                http::request<http::string_body> req;
                http::read(socket, buffer, req, ec);

                if (ec == http::error::end_of_stream) break;
                if (ec) break;

                auto res = handleRequest(req);
                bool keepAlive = res.keep_alive();
                http::write(socket, res, ec);

                if (ec || !keepAlive) break;
            }

            beast::error_code shutdownEc;
            socket.shutdown(tcp::socket::shutdown_send, shutdownEc);
        }
    }
    catch (const std::exception& e) {
        cerr << "Fatal server error: " << e.what() << endl;
        curl_global_cleanup();
        return 1;
    }

    curl_global_cleanup();
    return 0;
}
