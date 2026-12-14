#include "nginxwatch.hpp"

// Builds an RFC 5322 message. Callers guarantee that header values contain no CR or LF.
std::string buildMailText(const std::string& from, const std::string& to,
                          const std::string& subject, const std::string& body,
                          const std::string& date, const std::string& messageId) {
  return "Date: " + date + "\r\n" +
         "From: <" + from + ">\r\n" +
         "To: <" + to + ">\r\n" +
         "Subject: " + subject + "\r\n" +
         "Message-ID: " + messageId + "\r\n" +
         "MIME-Version: 1.0\r\n"
         "Content-Type: text/plain; charset=UTF-8\r\n"
         "Content-Transfer-Encoding: 8bit\r\n"
         "\r\n" + toCrlf(body) + "\r\n";
}
