// Public verification only. Never load a signing identity on a hosted runner.
import CryptoKit
import Foundation


let arguments = CommandLine.arguments
if arguments.count == 4,
   let publicKey = Data(base64Encoded: arguments[1]),
   let signature = Data(base64Encoded: arguments[2]) {
    let key = try Curve25519.Signing.PublicKey(rawRepresentation: publicKey)
    let manifest = try Data(contentsOf: URL(fileURLWithPath: arguments[3]))
    exit(key.isValidSignature(signature, for: manifest) ? 0 : 1)
}
guard arguments.count == 7,
      let publicKey = Data(base64Encoded: arguments[1]),
      let feedSignature = Data(base64Encoded: arguments[2]),
      let signedLength = Int(arguments[3]), signedLength > 0,
      let imageSignature = Data(base64Encoded: arguments[4]) else {
    exit(1)
}
let key = try Curve25519.Signing.PublicKey(rawRepresentation: publicKey)
let feed = try Data(contentsOf: URL(fileURLWithPath: arguments[5]))
let image = try Data(contentsOf: URL(fileURLWithPath: arguments[6]), options: .mappedIfSafe)
guard signedLength < feed.count,
      key.isValidSignature(feedSignature, for: feed.prefix(signedLength)),
      key.isValidSignature(imageSignature, for: image) else {
    exit(1)
}
