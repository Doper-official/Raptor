package apps;

import com.raptor.client.Client;

public class Main {
    public static void main(String[] args) throws Throwable {

        Client client =  new Client();
        Thread script = client.pStart();
        script.join();

    }
}
